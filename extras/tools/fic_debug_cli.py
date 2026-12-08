#!/usr/bin/env python3
"""Cross-instrument automated & AI-assisted observability CLI for Field_Instrument_Core.

Supports USB-CDC Serial (pyserial or native Windows PowerShell fallback) and Wi-Fi HTTP
(/api/health, /api/cmd, /download), plus FICLOG L1 log validation and retroactive
BOOT+... -> UTC reconstruction using HDR BOOT_SYNC anchors.
"""

import argparse
import datetime as dt
import json
import os
import pathlib
import re
import subprocess
import sys
import time
import urllib.error
import urllib.parse
import urllib.request

__filename__ = os.path.basename(__file__)
__version__ = "v1.0.0"

REC_TYPES = {"HDR", "LIFE", "FLT", "EVT", "AGG", "CMD", "DBG", "RAW"}
BOOT_RE = re.compile(r"^BOOT\+(\d+)\.(\d{3})s$")


def parse_kv_payload(payload: str) -> dict:
    out = {}
    for seg in payload.split(";"):
        seg = seg.strip()
        if not seg:
            continue
        if "=" in seg:
            k, v = seg.split("=", 1)
            out[k.strip()] = v.strip()
        else:
            out.setdefault("_msg", seg)
    return out


def parse_l1_lines(lines):
    records = []
    anchors = []
    gaps = []
    prev_seq = None
    last_hdr_epoch = None
    last_hdr_up_ms = None

    for idx, raw in enumerate(lines, 1):
        line = raw.rstrip("\r\n")
        if not line.startswith("L1|"):
            continue
        parts = line.split("|", 9)
        if len(parts) != 10:
            records.append({"line_no": idx, "valid": False, "raw": line, "error": "expected 10 fields"})
            continue

        _, seq_s, ts_utc, utc_off, app, fw, rec_type, lvl, cat, payload = parts
        try:
            seq = int(seq_s)
        except ValueError:
            records.append({"line_no": idx, "valid": False, "raw": line, "error": "non-int seq"})
            continue

        if prev_seq is not None:
            if seq == 1:
                gaps.append((prev_seq, seq, "REBOOT"))
            elif seq != prev_seq + 1:
                gaps.append((prev_seq, seq, f"GAP({seq - prev_seq - 1})"))
        prev_seq = seq

        kv = parse_kv_payload(payload)
        reconstructed_utc = ts_utc

        if rec_type == "HDR" and ts_utc.endswith("Z") and "up_ms" in kv:
            try:
                t_iso = dt.datetime.strptime(ts_utc, "%Y-%m-%dT%H:%M:%S.%fZ").replace(tzinfo=dt.timezone.utc)
                last_hdr_epoch = t_iso.timestamp()
                last_hdr_up_ms = int(kv["up_ms"])
                anchors.append((seq, ts_utc, last_hdr_up_ms, kv))
            except Exception:
                pass
        elif ts_utc.startswith("BOOT+") and last_hdr_epoch is not None and last_hdr_up_ms is not None:
            m = BOOT_RE.match(ts_utc)
            if m:
                boot_ms = int(m.group(1)) * 1000 + int(m.group(2))
                est_epoch = last_hdr_epoch - (last_hdr_up_ms - boot_ms) / 1000.0
                est_dt = dt.datetime.fromtimestamp(est_epoch, tz=dt.timezone.utc)
                reconstructed_utc = est_dt.strftime("%Y-%m-%dT%H:%M:%S.") + f"{int(est_dt.microsecond / 1000):03d}Z*"

        records.append({
            "line_no": idx,
            "valid": True,
            "seq": seq,
            "ts_utc": ts_utc,
            "ts_est_utc": reconstructed_utc,
            "utcOff": utc_off,
            "app": app,
            "fw": fw,
            "rec_type": rec_type,
            "lvl": lvl,
            "cat": cat,
            "kv": kv,
            "payload": payload,
            "known_type": rec_type in REC_TYPES,
        })

    if anchors:
        first_anchor_seq, first_iso, first_up_ms, _ = anchors[0]
        t0 = dt.datetime.strptime(first_iso, "%Y-%m-%dT%H:%M:%S.%fZ").replace(tzinfo=dt.timezone.utc).timestamp()
        for r in records:
            if r.get("valid") and r["seq"] < first_anchor_seq and r["ts_utc"].startswith("BOOT+"):
                m = BOOT_RE.match(r["ts_utc"])
                if m:
                    boot_ms = int(m.group(1)) * 1000 + int(m.group(2))
                    est_epoch = t0 - (first_up_ms - boot_ms) / 1000.0
                    est_dt = dt.datetime.fromtimestamp(est_epoch, tz=dt.timezone.utc)
                    r["ts_est_utc"] = est_dt.strftime("%Y-%m-%dT%H:%M:%S.") + f"{int(est_dt.microsecond / 1000):03d}Z*"

    return records, gaps


class Transport:
    def send_cmd(self, cmd: str, wait_s: float = 1.5) -> str:
        raise NotImplementedError

    def health_json(self) -> dict:
        raw = self.send_cmd("HEALTH", wait_s=1.5)
        for line in raw.splitlines():
            line = line.strip()
            if line.startswith("{"):
                return json.loads(line)
        raise RuntimeError(f"No JSON line in HEALTH output: {raw!r}")


class SerialTransport(Transport):
    def __init__(self, port: str, baud: int = 115200):
        self.port = port
        self.baud = baud

    def send_cmd(self, cmd: str, wait_s: float = 1.5) -> str:
        try:
            import serial  # type: ignore
            with serial.Serial(self.port, self.baud, timeout=0.25) as ser:
                ser.dtr = False
                ser.rts = False
                time.sleep(0.08)
                ser.reset_input_buffer()
                ser.write((cmd.strip() + "\n").encode("ascii"))
                ser.flush()
                deadline = time.time() + wait_s
                chunks = []
                while time.time() < deadline:
                    data = ser.read(4096)
                    if data:
                        chunks.append(data.decode("ascii", errors="replace"))
                        if "OK cid=" in "".join(chunks) or "ERR cid=" in "".join(chunks):
                            time.sleep(0.08)
                            extra = ser.read(4096)
                            if extra:
                                chunks.append(extra.decode("ascii", errors="replace"))
                            break
                return "".join(chunks)
        except ImportError:
            if os.name != "nt":
                raise RuntimeError("pyserial not installed on non-Windows host")
            wait_ms = max(250, int(wait_s * 1000))
            escaped = cmd.strip().replace("'", "''")
            ps = (
                f"$p = New-Object System.IO.Ports.SerialPort '{self.port}',{self.baud},'None',8,'One';"
                "$p.DtrEnable=$false; $p.RtsEnable=$false; $p.ReadTimeout=200; $p.Open();"
                "Start-Sleep -Milliseconds 100; $null=$p.ReadExisting();"
                f"$p.WriteLine('{escaped}');"
                f"$end=(Get-Date).AddMilliseconds({wait_ms}); $buf='';"
                "while((Get-Date) -lt $end){ try { $buf += $p.ReadExisting() } catch {};"
                " if($buf -match 'OK cid=\\d+' -or $buf -match 'ERR cid=\\d+'){ Start-Sleep -Milliseconds 60; $buf += $p.ReadExisting(); break };"
                " Start-Sleep -Milliseconds 40 };"
                "$p.Close(); Write-Output $buf"
            )
            res = subprocess.run(["powershell", "-NoProfile", "-Command", ps], capture_output=True, text=True)
            if res.returncode != 0:
                raise RuntimeError(res.stderr.strip() or f"PowerShell serial error on {self.port}")
            return res.stdout


class HttpTransport(Transport):
    def __init__(self, base_url: str, token: str = ""):
        self.base_url = base_url.rstrip("/")
        self.token = token

    def _headers(self) -> dict:
        h = {"Content-Type": "text/plain"}
        if self.token:
            h["X-FIC-Token"] = self.token
        return h

    def send_cmd(self, cmd: str, wait_s: float = 3.0) -> str:
        req = urllib.request.Request(
            f"{self.base_url}/api/cmd",
            data=cmd.strip().encode("ascii"),
            headers=self._headers(),
            method="POST",
        )
        try:
            with urllib.request.urlopen(req, timeout=max(3.0, wait_s)) as resp:
                return resp.read().decode("ascii", errors="replace")
        except urllib.error.HTTPError as e:
            body = e.read().decode("ascii", errors="replace")
            raise RuntimeError(f"HTTP {e.code}: {body}") from e

    def health_json(self) -> dict:
        req = urllib.request.Request(f"{self.base_url}/api/health", headers=self._headers(), method="GET")
        with urllib.request.urlopen(req, timeout=3.0) as resp:
            return json.loads(resp.read().decode("ascii", errors="replace"))

    def download_file(self, remote_path: str, dst_path: pathlib.Path, fs_key: str = "sd"):
        q = urllib.parse.urlencode({"file": remote_path, "fs": fs_key})
        req = urllib.request.Request(f"{self.base_url}/download?{q}", headers=self._headers(), method="GET")
        with urllib.request.urlopen(req, timeout=15.0) as resp:
            dst_path.write_bytes(resp.read())


def check_health_warnings(h: dict) -> list:
    warns = []
    if h.get("dram_free", 999999) < 60000:
        warns.append(f"LOW DRAM0 free={h.get('dram_free')} B (< 60000 B)")
    if h.get("i2c0_err", 0) > 0:
        warns.append(f"I2C0 errors={h.get('i2c0_err')}")
    if h.get("drop_evt", 0) > 0:
        warns.append(f"Dropped EVT log records={h.get('drop_evt')}")
    tasks_str = str(h.get("tasks", ""))
    for m in re.finditer(r"(\w+)=(\d+)", tasks_str):
        hwm = int(m.group(2))
        if 0 < hwm < 1500:
            warns.append(f"Tight stack HWM on {m.group(1)}={hwm} B (< 1500 B)")
    return warns


def main():
    print(f"=== {__filename__} {__version__} ===")
    ap = argparse.ArgumentParser(description="Field Instrument Core automated debug & triage CLI")
    grp = ap.add_mutually_exclusive_group(required=True)
    grp.add_argument("--serial", help="USB-CDC COM port (e.g. COM5)")
    grp.add_argument("--http", help="Device portal URL (e.g. http://192.168.1.50)")
    grp.add_argument("--parse-log", help="Validate & retroactively timestamp a local FICLOG L1 file")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--token", default="", help="Optional X-FIC-Token for HTTP remote commands")

    sub = ap.add_subparsers(dest="subcmd")
    c_cmd = sub.add_parser("cmd", help="Send a raw CLI command")
    c_cmd.add_argument("line")
    c_cmd.add_argument("--wait", type=float, default=1.5)

    sub.add_parser("health", help="Query HEALTH JSON and run resource threshold checks")
    sub.add_parser("life", help="Query Birth & Life Record JSON")

    c_dump = sub.add_parser("logdump", help="Dump PSRAM history ring lines")
    c_dump.add_argument("--lines", type=int, default=60)

    c_walk = sub.add_parser("ui-walk", help="Step tiles and optionally capture BMP screenshots")
    c_walk.add_argument("--tiles", type=int, default=7)
    c_walk.add_argument("--shot", action="store_true")
    c_walk.add_argument("--out-dir", default="triage_shots")

    c_tri = sub.add_parser("triage-bundle", help="Collect full diagnostic markdown report")
    c_tri.add_argument("--out", default="")

    args = ap.parse_args()

    if args.parse_log:
        p = pathlib.Path(args.parse_log)
        lines = p.read_text(encoding="ascii", errors="replace").splitlines()
        recs, gaps = parse_l1_lines(lines)
        bad = [r for r in recs if not r.get("valid")]
        print(f"Parsed {len(recs)} L1 records ({len(bad)} invalid, {len(gaps)} seq transitions).")
        for g in gaps[:20]:
            print(f"  [SEQ] {g[0]} -> {g[1]} ({g[2]})")
        for r in recs[:15]:
            if r.get("valid"):
                print(f"  #{r['seq']} [{r['ts_est_utc']} off={r['utcOff']}] {r['app']}:{r['fw']} {r['rec_type']}/{r['lvl']}/{r['cat']} {r['payload']}")
        sys.exit(0 if not bad else 1)

    tr = SerialTransport(args.serial, args.baud) if args.serial else HttpTransport(args.http, args.token)
    subcmd = args.subcmd or "health"

    if subcmd == "cmd":
        print(tr.send_cmd(args.line, wait_s=args.wait))
    elif subcmd == "health":
        h = tr.health_json()
        print(json.dumps(h, indent=2))
        warns = check_health_warnings(h)
        if warns:
            for w in warns:
                print(f"[WARN] {w}")
            sys.exit(2)
        print("[PASS] Health thresholds clean.")
    elif subcmd == "life":
        print(tr.send_cmd("LIFE", wait_s=1.5))
    elif subcmd == "logdump":
        print(tr.send_cmd(f"LOGDUMP {args.lines}", wait_s=2.0))
    elif subcmd == "ui-walk":
        out_dir = pathlib.Path(args.out_dir)
        if args.shot:
            out_dir.mkdir(parents=True, exist_ok=True)
        for t in range(args.tiles):
            print(f"--- Tile {t} ---")
            print(tr.send_cmd(f"UI TILE {t}", wait_s=1.0).strip())
            time.sleep(0.35)
            if args.shot:
                res = tr.send_cmd("SHOT", wait_s=4.0).strip()
                print(f"  SHOT: {res}")
                if isinstance(tr, HttpTransport):
                    m = re.search(r"path=(\S+)", res)
                    if m:
                        remote_p = m.group(1)
                        local_p = out_dir / f"tile_{t}_{pathlib.Path(remote_p).name}"
                        tr.download_file(remote_p, local_p)
                        print(f"  Saved {local_p} ({local_p.stat().st_size} B)")
        tr.send_cmd("UI TILE 0", wait_s=1.0)
    elif subcmd == "triage-bundle":
        sections = [
            ("VER", tr.send_cmd("VER", wait_s=1.5)),
            ("HEALTH", tr.send_cmd("HEALTH", wait_s=1.5)),
            ("LIFE", tr.send_cmd("LIFE", wait_s=1.5)),
            ("STACK", tr.send_cmd("STACK", wait_s=1.5)),
            ("I2C", tr.send_cmd("I2C", wait_s=1.5)),
            ("LOGDUMP", tr.send_cmd("LOGDUMP 100", wait_s=2.5)),
        ]
        md = [f"# Field Instrument Triage Bundle ({dt.datetime.now(dt.timezone.utc).isoformat()})", ""]
        for title, body in sections:
            md.append(f"## {title}\n```text\n{body.strip()}\n```\n")
        report = "\n".join(md)
        if args.out:
            pathlib.Path(args.out).write_text(report, encoding="ascii")
            print(f"Wrote triage report to {args.out}")
        else:
            print(report)


if __name__ == "__main__":
    main()
