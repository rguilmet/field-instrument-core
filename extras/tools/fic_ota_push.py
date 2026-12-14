#!/usr/bin/env python3
"""Dual-layer validated Wi-Fi OTA uploader for Field_Instrument_Core instruments."""

import argparse
import hashlib
import http.client
import json
import os
import re
import struct
import sys
import time
import urllib.error
import urllib.parse
import urllib.request

__filename__ = os.path.basename(__file__)
__version__ = "v1.0.0"

TAG_RE = re.compile(
    rb"FIC_APP_TAG:APP=([A-Za-z0-9._+-]+);BOARD=([A-Za-z0-9._+-]+);FW=([A-Za-z0-9._+-]+)\n"
)


def parse_bin_metadata(bin_path: str):
    with open(bin_path, "rb") as f:
        data = f.read()
    if len(data) < 40 or data[0] != 0xE9:
        raise ValueError("Invalid ESP32 firmware binary (missing 0xE9 header magic)")
    magic = struct.unpack_from("<I", data, 0x20)[0]
    if magic != 0xABCD5432:
        raise ValueError(f"Invalid esp_app_desc magic at offset 0x20: 0x{magic:08X}")
    tags = []
    for m in TAG_RE.finditer(data):
        tags.append(
            {
                "app": m.group(1).decode("ascii"),
                "board": m.group(2).decode("ascii"),
                "fw": m.group(3).decode("ascii"),
            }
        )
    sha256 = hashlib.sha256(data).hexdigest()
    return data, tags, sha256


def http_get_json(base_url: str, path: str, token: str = "", timeout: float = 6.0):
    url = base_url.rstrip("/") + path
    headers = {"Accept": "application/json"}
    if token:
        headers["X-FIC-Token"] = token
    req = urllib.request.Request(url, headers=headers, method="GET")
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        return json.loads(resp.read().decode("utf-8"))


def post_ota_multipart(base_url: str, filename: str, payload: bytes, token: str = "", timeout: float = 120.0):
    parsed = urllib.parse.urlparse(base_url.rstrip("/"))
    if parsed.scheme not in ("http", "https") or not parsed.netloc:
        raise ValueError(f"Invalid base URL: {base_url}")

    boundary = "----FicOtaBoundary7a9c3e21"
    part_hdr = (
        f"--{boundary}\r\n"
        f'Content-Disposition: form-data; name="firmware"; filename="{filename}"\r\n'
        f"Content-Type: application/octet-stream\r\n\r\n"
    ).encode("ascii")
    part_ftr = f"\r\n--{boundary}--\r\n".encode("ascii")
    body_len = len(part_hdr) + len(payload) + len(part_ftr)

    headers = {
        "Content-Type": f"multipart/form-data; boundary={boundary}",
        "Content-Length": str(body_len),
        "Connection": "close",
    }
    if token:
        headers["X-FIC-Token"] = token

    conn_cls = http.client.HTTPSConnection if parsed.scheme == "https" else http.client.HTTPConnection
    conn = conn_cls(parsed.netloc, timeout=timeout)
    try:
        target_path = (parsed.path.rstrip("/") or "") + "/api/ota"
        conn.putrequest("POST", target_path)
        for k, v in headers.items():
            conn.putheader(k, v)
        conn.endheaders()

        conn.send(part_hdr)
        chunk_sz = 16384
        for off in range(0, len(payload), chunk_sz):
            conn.send(payload[off : off + chunk_sz])
        conn.send(part_ftr)

        resp = conn.getresponse()
        raw = resp.read().decode("utf-8", errors="replace")
        return resp.status, raw
    finally:
        conn.close()


def main():
    print(f"=== {__filename__} {__version__} ===")
    ap = argparse.ArgumentParser(description="Push validated firmware OTA over HTTP to Field_Instrument_Core device.")
    ap.add_argument("--url", required=True, help="Device base URL, e.g. http://mfs.local or http://192.168.1.228")
    ap.add_argument("--bin", required=True, help="Path to compiled .ino.bin firmware image")
    ap.add_argument("--token", default="", help="Optional X-FIC-Token if configured on device")
    ap.add_argument("--force", action="store_true", help="Skip /api/info pre-flight compatibility check")
    ap.add_argument("--no-wait", action="store_true", help="Do not poll /api/health after reboot")
    ap.add_argument("--timeout", type=float, default=35.0, help="Post-reboot health wait timeout in seconds")
    args = ap.parse_args()

    try:
        payload, tags, sha256 = parse_bin_metadata(args.bin)
    except Exception as exc:
        print(f"[ERROR] {exc}")
        return 2

    print(f"[BIN] {os.path.basename(args.bin)} | {len(payload)} B | sha256={sha256[:12]}...")
    if tags:
        for t in tags:
            print(f"[TAG] APP={t['app']} BOARD={t['board']} FW={t['fw']}")
    else:
        print("[WARN] No FIC_APP_TAG found inside binary.")

    pre_abn = None
    expected_fw = tags[0]["fw"] if tags else None

    if not args.force:
        try:
            info = http_get_json(args.url, "/api/info", token=args.token)
        except Exception as exc:
            print(f"[ERROR] Failed to query {args.url}/api/info: {exc}")
            return 3
        print(
            f"[TARGET] app={info.get('app')} board={info.get('board')} fw={info.get('fw')} "
            f"ota_ready={info.get('ota_ready')} write_locked={info.get('write_locked')}"
        )
        if not info.get("ota_ready"):
            print("[ERROR] Device reports ota_ready=false.")
            return 4
        if info.get("write_locked"):
            print(f"[ERROR] Device is write-locked: {info.get('lock_reason')}")
            return 4
        if info.get("token_required") and not args.token:
            print("[ERROR] Device requires X-FIC-Token; pass --token <val>.")
            return 4

        matched = [t for t in tags if t["app"] == info.get("app") and t["board"] == info.get("board")]
        if not matched:
            print(
                f"[ERROR] Target mismatch! Device requires APP={info.get('app')};BOARD={info.get('board')}, "
                f"binary has {tags}"
            )
            return 5
        expected_fw = matched[0]["fw"]

        try:
            health = http_get_json(args.url, "/api/health", token=args.token)
            pre_abn = health.get("abn_n")
            print(f"[HEALTH PRE] boot_n={health.get('boot_n')} abn_n={pre_abn} dram_free={health.get('dram_free')}")
        except Exception as exc:
            print(f"[WARN] Could not read pre-OTA /api/health: {exc}")

    print("[OTA] Streaming firmware to /api/ota...")
    status, raw = post_ota_multipart(args.url, os.path.basename(args.bin), payload, token=args.token)
    print(f"[OTA] HTTP {status}: {raw}")
    if status != 200:
        return 6

    try:
        rsp = json.loads(raw)
        if not rsp.get("ok"):
            return 6
    except Exception:
        return 6

    if args.no_wait:
        return 0

    print("[WAIT] Waiting for device reboot and /api/health...")
    time.sleep(3.5)
    deadline = time.time() + max(5.0, args.timeout)
    while time.time() < deadline:
        try:
            h = http_get_json(args.url, "/api/health", token=args.token, timeout=3.0)
            post_abn = h.get("abn_n")
            print(
                f"[HEALTH POST] fw={h.get('fw')} boot_n={h.get('boot_n')} "
                f"abn_n={post_abn} dram_free={h.get('dram_free')}"
            )
            if pre_abn is not None and post_abn != pre_abn:
                print(f"[ERROR] Abnormal reset counter incremented during OTA ({pre_abn} -> {post_abn})!")
                return 7
            if expected_fw and str(h.get("fw", "")).lstrip("v") != expected_fw.lstrip("v"):
                print(f"[WARN] Reported fw={h.get('fw')} differs from tag FW={expected_fw}")
            print("[PASS] OTA verified cleanly.")
            return 0
        except Exception:
            time.sleep(1.5)

    print("[WARN] Timed out waiting for /api/health after reboot.")
    return 8


if __name__ == "__main__":
    sys.exit(main())
