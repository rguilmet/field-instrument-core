#!/usr/bin/env python3
"""Host unit test and C++17 syntax verification harness for Field_Instrument_Core."""

import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

__filename__ = os.path.basename(__file__)
__version__ = "v1.5.0"

UNIT_DIR = pathlib.Path(__file__).resolve().parent
CORE_ROOT = UNIT_DIR.parent.parent
SRC_DIR = CORE_ROOT / "src"
TOOLS_DIR = CORE_ROOT / "extras" / "tools"
SCRIPTS_DIR = CORE_ROOT / "scripts"


def find_host_cpp_compiler():
    for candidate in ("g++", "clang++", "cl"):
        found = shutil.which(candidate)
        if found:
            return candidate, found
    return None, None


def find_xtensa_cpp_compiler():
    local_app_data = os.environ.get("LOCALAPPDATA", "")
    if not local_app_data:
        return None
    tools_root = pathlib.Path(local_app_data) / "Arduino15" / "packages" / "esp32" / "tools" / "esp-x32"
    if not tools_root.is_dir():
        return None
    matches = sorted(tools_root.rglob("xtensa-esp32s3-elf-g++.exe"))
    return str(matches[-1]) if matches else None


def run_syntax_checks(xtensa_gpp):
    print(f"[*] Running ESP32-S3 C++17 syntax checks via {os.path.basename(xtensa_gpp)}...")
    targets = [
        UNIT_DIR / "test_fic_core.cpp",
        SRC_DIR / "fusion" / "fic_ahrs_9dof.cpp",
        SRC_DIR / "ble" / "fic_ble_protocol.cpp",
        SRC_DIR / "diag" / "fic_log_format.cpp",
        SRC_DIR / "diag" / "fic_ui_sim.cpp",
        SRC_DIR / "power" / "fic_battery_adc.cpp",
    ]
    for tgt in targets:
        cmd = [
            xtensa_gpp,
            "-std=c++17",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-fsyntax-only",
            f"-I{SRC_DIR}",
            str(tgt),
        ]
        res = subprocess.run(cmd, capture_output=True, text=True)
        if res.returncode != 0:
            print(res.stdout)
            print(res.stderr)
            raise RuntimeError(f"Syntax check failed for {tgt}")
    print("[PASS] ESP32-S3 C++17 -Wall -Wextra -Werror syntax check passed.")


def run_native_cpp_tests(comp_name, comp_path):
    print(f"[*] Compiling & executing host C++ suite via {comp_name} ({comp_path})...")
    with tempfile.TemporaryDirectory() as tmpdir:
        exe_path = pathlib.Path(tmpdir) / ("test_fic_core.exe" if os.name == "nt" else "test_fic_core")
        srcs = [
            str(UNIT_DIR / "test_fic_core.cpp"),
            str(SRC_DIR / "fusion" / "fic_ahrs_9dof.cpp"),
            str(SRC_DIR / "ble" / "fic_ble_protocol.cpp"),
            str(SRC_DIR / "diag" / "fic_log_format.cpp"),
            str(SRC_DIR / "diag" / "fic_ui_sim.cpp"),
            str(SRC_DIR / "power" / "fic_battery_adc.cpp"),
        ]
        if comp_name == "cl":
            cmd = [comp_path, "/std:c++17", "/W4", "/WX", f"/I{SRC_DIR}", *srcs, f"/Fe:{exe_path}"]
        else:
            cmd = [comp_path, "-std=c++17", "-Wall", "-Wextra", "-Werror", f"-I{SRC_DIR}", *srcs, "-lm", "-o", str(exe_path)]
        build = subprocess.run(cmd, capture_output=True, text=True)
        if build.returncode != 0:
            print(build.stdout)
            print(build.stderr)
            raise RuntimeError("Native C++ host test compilation failed")
        run = subprocess.run([str(exe_path)], capture_output=True, text=True)
        print(run.stdout.strip())
        if run.returncode != 0:
            print(run.stderr)
            raise RuntimeError("Native C++ host test binary failed")


class CoreInvariantTests(unittest.TestCase):
    def test_orient_tables_determinant_plus_one(self):
        # Verify all 8 AHRS orientation permutations defined in fic_ahrs_9dof.cpp have det = +1
        tables = [
            ((1, 0, 0), (0, 1, 0), (0, 0, 1)),
            ((0, -1, 0), (1, 0, 0), (0, 0, 1)),
            ((-1, 0, 0), (0, -1, 0), (0, 0, 1)),
            ((0, 1, 0), (-1, 0, 0), (0, 0, 1)),
            ((1, 0, 0), (0, -1, 0), (0, 0, -1)),
            ((0, 1, 0), (1, 0, 0), (0, 0, -1)),
            ((-1, 0, 0), (0, 1, 0), (0, 0, -1)),
            ((0, -1, 0), (-1, 0, 0), (0, 0, -1)),
        ]
        for m in tables:
            det = (
                m[0][0] * (m[1][1] * m[2][2] - m[2][1] * m[1][2])
                - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
                + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0])
            )
            self.assertEqual(det, 1)

    def test_core_files_under_line_and_ascii_caps(self):
        for p in SRC_DIR.rglob("*"):
            if not p.is_file():
                continue
            raw = p.read_bytes()
            self.assertLessEqual(raw.count(b"\n") + 1, 800, f"{p} exceeded 800 lines")
            self.assertLess(len(raw), 46080, f"{p} exceeded 46080 bytes")
            self.assertFalse(any(b > 127 for b in raw), f"{p} has non-ASCII bytes")


class FicpProtocolTests(unittest.TestCase):
    @staticmethod
    def _crc16_ccitt(data: bytes) -> int:
        crc = 0xFFFF
        for b in data:
            crc ^= b << 8
            for _ in range(8):
                crc = ((crc << 1) ^ 0x1021) & 0xFFFF if (crc & 0x8000) else (crc << 1) & 0xFFFF
        return crc

    def test_ficp_uuid_le_bytes_match_cpp(self):
        import uuid
        expected = bytes(reversed(uuid.UUID("5f494350-0001-4b10-a8e1-464943500001").bytes))
        cpp_text = (SRC_DIR / "ble" / "fic_ble_companion.cpp").read_text(encoding="ascii")
        le_csv = ", ".join(f"0x{b:02x}" for b in expected)
        self.assertIn(le_csv, cpp_text)

    def test_ficp_frame_vector(self):
        import struct
        import zlib
        payload = b'{"section":"all"}'
        body = struct.pack("<BBBHH", 0x01, 0x10, 0x02, 17, len(payload)) + payload
        self.assertEqual(self._crc16_ccitt(b"123456789"), 0x29B1)
        self.assertEqual(zlib.crc32(b"123456789") & 0xFFFFFFFF, 0xCBF43926)
        crc = self._crc16_ccitt(body)
        frame = b"\xAA\x55" + body + struct.pack("<H", crc)
        self.assertEqual(len(frame), 11 + len(payload))


class RedactDatasetTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if str(TOOLS_DIR) not in sys.path:
            sys.path.insert(0, str(TOOLS_DIR))
        import redact_dataset
        cls.rd = redact_dataset

    def test_json_paths_local_tokens_and_idempotency(self):
        import io
        import json

        tok = "PrivCall" + "Sign77"
        pat = "Priv" + "Street" + " 99"
        wpass = "Bench" + "Pass99"
        win_path = "C:" + "\\Users\\" + "bob\\MyBenchRepo\\logs\\run1.csv"
        json_win_path = "C:" + "\\Users\\" + "bob\\MyBenchRepo\\cfg.json"
        uri_path = "file:///" + "C:/Users/" + "bob/MyBenchRepo/README.md"
        posix_path = "/home/" + "bob/MyBenchRepo/data.txt"
        ext_home = "C:" + "\\Users\\" + "bob\\Desktop\\notes.txt"

        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp) / "MyBenchRepo"
            bench = root / "characterization"
            bench.mkdir(parents=True)
            out_dir = pathlib.Path(tmp) / "shared_export"

            (root / ".secrets.local").write_text(
                json.dumps({
                    "forbidden_tokens": [tok],
                    "forbidden_patterns": [{"pattern": r"PrivStreet\s+\d+", "case_insensitive": True}],
                    "forbidden_filenames": [".secrets.local"],
                }),
                encoding="utf-8",
            )
            (bench / ".secrets.local").write_text("{}", encoding="utf-8")

            compact_json = bench / "compact.json"
            compact_json.write_text(
                json.dumps({
                    "wifi_" + "ssid": "LabNet",
                    "wifi_" + "password": wpass,
                    "cc": 1600,
                    "gains": [1.0, 2.5],
                }, separators=(",", ":")),
                encoding="utf-8",
            )

            indented_json = bench / "indented.json"
            indented_json.write_text(
                json.dumps({
                    "ntrip_" + "user": "real_user",
                    "ntrip_" + "password": wpass,
                    "remote_" + "cmd_token": "tok_live_" + "123",
                    "source_cfg": json_win_path,
                    "flag": True,
                }, indent=2) + "\n",
                encoding="utf-8",
            )

            notes = bench / "notes.txt"
            notes.write_text(
                f"op={tok}\naddr={pat}\nwin={win_path}\nuri={uri_path}\nposix={posix_path}\next={ext_home}\n",
                encoding="utf-8",
            )

            buf = io.StringIO()
            old_out = sys.stdout
            try:
                sys.stdout = buf
                parser = self.rd.build_parser()
                s1 = self.rd.process_paths(parser.parse_args([
                    str(bench),
                    "--repo-root", str(root),
                    "--out-dir", str(out_dir),
                    "--json-key", "flag=false",
                ]))
                self.assertEqual(s1["modified"], 3)
                self.assertFalse((out_dir / ".secrets.local").exists())

                out_compact = (out_dir / "compact.json").read_text(encoding="utf-8")
                self.assertNotIn("\n", out_compact.strip())
                c_obj = json.loads(out_compact)
                self.assertEqual(c_obj["wifi_" + "ssid"], "Your_SSID")
                self.assertEqual(c_obj["wifi_" + "password"], "Your_PASSWORD")
                self.assertEqual(c_obj["cc"], 1600)
                self.assertEqual(c_obj["gains"], [1.0, 2.5])

                out_indented = (out_dir / "indented.json").read_text(encoding="utf-8")
                i_obj = json.loads(out_indented)
                self.assertEqual(i_obj["ntrip_" + "user"], "Your_USER")
                self.assertEqual(i_obj["ntrip_" + "password"], "Your_PASSWORD")
                self.assertEqual(i_obj["remote_cmd_token"], "")
                self.assertEqual(i_obj["flag"], False)
                self.assertIn("<REPO_ROOT>\\cfg.json", i_obj["source_cfg"])

                out_notes = (out_dir / "notes.txt").read_text(encoding="utf-8")
                for secret in (tok, pat, "bob"):
                    self.assertNotIn(secret, out_notes)
                self.assertIn("<REPO_ROOT>\\logs\\run1.csv", out_notes)
                self.assertIn("<REPO_ROOT>/README.md", out_notes)
                self.assertIn("<REPO_ROOT>/data.txt", out_notes)
                self.assertIn("<USER_HOME>\\Desktop\\notes.txt", out_notes)

                s2 = self.rd.process_paths(parser.parse_args([str(out_dir), "--repo-root", str(root), "--dry-run"]))
                self.assertEqual(s2["modified"], 0)
            finally:
                sys.stdout = old_out

            captured = buf.getvalue()
            for secret in (tok, pat, wpass, "bob", "LabNet", "tok_live_123"):
                self.assertNotIn(secret, captured)


class CheckSecretsV2Tests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if str(SCRIPTS_DIR) not in sys.path:
            sys.path.insert(0, str(SCRIPTS_DIR))
        import check_secrets
        cls.cs = check_secrets

    def test_canonical_copy_in_sync_and_version(self):
        canonical = (SCRIPTS_DIR / "check_secrets.py").read_bytes()
        template = (CORE_ROOT / "extras" / "project_template" / "scripts" / "check_secrets.py").read_bytes()
        self.assertEqual(canonical, template)
        self.assertEqual(self.cs.__version__, "v2.0.0")

    def test_forbidden_and_safe_filenames(self):
        forbidden_cases = [
            ".secrets.local",
            "app/google-services.json",
            "ios/GoogleService-Info.plist",
            "lib/firebase_options.dart",
            ".dev.vars",
            ".dev.vars.local",
            "wrangler.secrets.json",
            "infra/terraform.tfstate",
            "infra/prod.tfstate.backup",
            "keys/id_rsa",
            "keys/id_ed25519",
            ".env",
            ".env.production",
            "deploy/etc/default/e220-pacer",
        ]
        for rel in forbidden_cases:
            res = self.cs.check_forbidden_filename(rel, self.cs.DEFAULT_FORBIDDEN_FILENAMES)
            self.assertIsNotNone(res, f"Expected forbidden filename match for {rel}")

        safe_cases = [
            ".env.example",
            ".env.sample",
            ".env.template",
            ".dev.vars.example",
            "deploy/etc/default/e220-pacer.example",
            "README.md",
        ]
        for rel in safe_cases:
            res = self.cs.check_forbidden_filename(rel, self.cs.DEFAULT_FORBIDDEN_FILENAMES)
            self.assertIsNone(res, f"Unexpected forbidden filename match for {rel}: {res}")

    def test_cloud_iot_positive_detection_and_safe_vectors(self):
        positive_vectors = [
            ("GCP API key", "AIza" + "SyA1234567890abcdefGHIJKLMNOPQRSTUV"),
            ("GCP service account", '"type": "' + 'service_account"'),
            ("GCP private_key_id", '"private_key_id": "' + '0123456789abcdef0123456789abcdef"'),
            ("Google OAuth secret", "GOCSPX-" + "AbCdEfGhIjKlMnOpQrStUvWx"),
            ("OAuth client_secret", '"client_secret": "' + 'real_oauth_secret_99"'),
            ("Cloudflare token", "CLOUDFLARE_API_TOKEN=" + "cf_live_token_1234567890abcdef1234"),
            ("Cloudflare tunnel", "eyJhIjoi" + ("A" * 44) + "=="),
            ("Cloudflare origin CA", "v1.0-" + ("a1b2c3d4" * 3) + "-" + ("0f" * 73)),
            ("AWS AKIA", "AKIA" + "IOSFODNN7EXAMPLE"),
            ("AWS ASIA", "ASIA" + "IOSFODNN7EXAMPLE"),
            ("AWS Secret", "AWS_SECRET_ACCESS_KEY=" + "wJalrXUtnF" + "EMI/K7MDENG/bPxRfiCYEXAMPLEKEY"),
            ("Azure connstr", "DefaultEndpointsProtocol=" + "https;AccountName=acct;AccountKey=" + ("A" * 24) + "=="),
            ("Azure SAS", "?sv=2023-11-03&ss=b&sig=" + ("B" * 24) + "%3D"),
            ("Azure SharedAccessKey", "SharedAccessKey=" + ("C" * 32) + "="),
            ("Azure client secret", "AZURE_CLIENT_SECRET=" + "az_secret_value_1234567890"),
            ("SSH OpenSSH key", "-----BEGIN " + "OPENSSH PRIVATE KEY-----"),
            ("SSH RSA key", "-----BEGIN " + "RSA PRIVATE KEY-----"),
            ("Export NTRIP pass", "export NTRIP_PASSWORD=" + "BasePass99"),
            ("MQTT token", "MQTT_TOKEN=" + "mqtt_live_tok_88"),
            ("Bearer token", "Authorization: " + "Bearer " + "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9"),
            ("MQTT URI creds", "mqtt" + "://iotuser:" + "LivePass99" + "@broker.iot.net:8883"),
            ("JSON ntrip pass", '"ntrip_' + 'password": "' + 'LivePass99"'),
            ("RFC1918 192.168.x", "host=" + "192.168." + "55.10"),
            ("RFC1918 10.x", "host=" + "10.0." + "1.5"),
            ("RFC1918 172.16.x", "host=" + "172.16." + "4.2"),
            ("Tailscale CGNAT", "host=" + "100.64." + "2.9"),
            ("Tailscale host", "ssh " + "rtkbase." + "ts.net"),
            ("LAN host", "url=http://gateway." + "lan"),
            ("home.arpa host", "nas." + "home.arpa"),
            ("SSH remote user@host", "ssh " + "pi@mybase." + "local"),
        ]

        safe_vectors = [
            "192.168.4.1",
            "192.0.2.10",
            "http://rtk.local/",
            "http://mfs.local/",
            "http://dpm.local/",
            "platform.local.txt",
            '"wifi_password": "Your_PASSWORD"',
            '"ntrip_password": "Your_PASSWORD"',
            '"client_secret": "YOUR_CLIENT_SECRET"',
            "NTRIP_PASSWORD=YOUR_PASSWORD",
            "NTRIP_PASSWORD=$MY_PASS",
            "Authorization: Bearer <TOKEN>",
            "Authorization: Bearer ${TOKEN}",
            "mqtt://user:YOUR_PASS@example.com:8883",
            "ssh user@example.com",
        ]

        with tempfile.TemporaryDirectory() as tmp:
            tmp_root = pathlib.Path(tmp)
            for label, payload in positive_vectors:
                f = tmp_root / "leak.txt"
                f.write_text(payload + "\n", encoding="utf-8")
                hits = self.cs.scan_file(str(f), str(tmp_root), self.cs.DEFAULT_FORBIDDEN_PATTERNS, set())
                self.assertGreater(len(hits), 0, f"Missed positive secret vector: {label}")

            safe_file = tmp_root / "safe.txt"
            safe_file.write_text("\n".join(safe_vectors) + "\n", encoding="utf-8")
            hits = self.cs.scan_file(str(safe_file), str(tmp_root), self.cs.DEFAULT_FORBIDDEN_PATTERNS, set())
            self.assertEqual(hits, [], f"False positive(s) on safe vectors: {hits}")


def main():
    print(f"=== {__filename__} {__version__} ===")
    xtensa_gpp = find_xtensa_cpp_compiler()
    if xtensa_gpp:
        run_syntax_checks(xtensa_gpp)
    else:
        print("[*] xtensa-esp32s3-elf-g++ not found; skipping cross-compiler syntax pass.")

    comp_name, comp_path = find_host_cpp_compiler()
    if comp_path:
        run_native_cpp_tests(comp_name, comp_path)
    else:
        print("[*] No native host C++ compiler (g++/clang++/cl) in PATH; skipping host binary execution.")

    suite = unittest.TestSuite()
    suite.addTests(unittest.defaultTestLoader.loadTestsFromTestCase(CoreInvariantTests))
    suite.addTests(unittest.defaultTestLoader.loadTestsFromTestCase(FicpProtocolTests))
    suite.addTests(unittest.defaultTestLoader.loadTestsFromTestCase(RedactDatasetTests))
    suite.addTests(unittest.defaultTestLoader.loadTestsFromTestCase(CheckSecretsV2Tests))
    result = unittest.TextTestRunner(verbosity=2).run(suite)
    sys.exit(0 if result.wasSuccessful() else 1)


if __name__ == "__main__":
    main()
