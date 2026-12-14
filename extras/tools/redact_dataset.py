#!/usr/bin/env python3
"""
redact_dataset.py - Shared Dataset, Log, and Config Redaction Utility
for Field_Instrument_Core and derived Field Instrument repositories.

Safely scrubs Wi-Fi/NTRIP/API credentials, private .secrets.local tokens,
cryptographic keys, and local machine paths before sharing characterization
data, SD logs, or example configs.
"""

import argparse, io, json, os, pathlib, re, shutil, subprocess, sys, tempfile

__filename__ = os.path.basename(__file__)
__version__ = "v1.0.0"

DEFAULT_TEXT_EXTS = {
    ".json", ".txt", ".log", ".csv", ".md", ".yaml", ".yml",
    ".ini", ".cfg", ".xml", ".html", ".py", ".sh", ".ps1",
}
DEFAULT_SKIP_FILENAMES = {".secrets.local", "sample.secrets.local", "check_secrets.py", "redact_dataset.py"}

DEFAULT_JSON_RULES = {
    "wifi_ssid": ("Your_SSID", {"Your_SSID", "YourWiFiSSID", "Your-SSID-Here", "sample_ssid", ""}),
    "wifi_password": ("Your_PASSWORD", {"Your_PASSWORD", "Your-Password-Here", "YourWiFiPassword", "sample_password", ""}),
    "ap_password": ("Your_PASSWORD", {"Your_PASSWORD", "Your-Password-Here", "YourWiFiPassword", "sample_password", ""}),
    "ntrip_password": ("Your_PASSWORD", {"Your_PASSWORD", "Your-Password-Here", "YourWiFiPassword", "sample_password", ""}),
    "ntrip_user": ("Your_USER", {"Your_USER", ""}),
    "remote_cmd_token": ("", {""}),
    "api_key": ("", {""}),
    "auth_token": ("", {""}),
}

PEM_HEADER = "-----BEGIN " + "(?:RSA|OPENSSH|DSA|EC|PGP) PRIVATE KEY-----"
PEM_FOOTER = "-----END " + "(?:RSA|OPENSSH|DSA|EC|PGP) PRIVATE KEY-----"
RE_PEM_BLOCK = re.compile(PEM_HEADER + r"[\s\S]*?" + PEM_FOOTER, re.MULTILINE)
RE_PEM_LINE = re.compile(PEM_HEADER + r"[^\r\n]*")
RE_GITHUB_PAT = re.compile(r"\b(?:ghp|gho|ghu|ghs|ghr)_[A-Za-z0-9_]{36}\b|\bgithub_pat_[A-Za-z0-9_]{82}\b")
RE_AWS_KEY = re.compile(r"\bAKIA[0-9A-Z]{16}\b")
RE_INLINE_WIFI_PASS = re.compile(
    r'("wifi_' + r'password"\s*:\s*")(?!(?:Your-Password-Here|YourWiFiPassword|Your_PASSWORD|sample_password)")([^"]+)(")',
    re.IGNORECASE,
)
RE_INLINE_WIFI_SSID = re.compile(
    r'("wifi_' + r'ssid"\s*:\s*")(?!(?:Your_SSID|YourWiFiSSID|Your-SSID-Here|sample_ssid)")([^"]+)(")',
    re.IGNORECASE,
)
RE_URI_USER_HOME = re.compile(r"file:///[A-Za-z]:[/\\]Users[/\\][A-Za-z0-9_.-]+", re.IGNORECASE)
RE_WIN_USER_HOME = re.compile(r"[A-Za-z]:(?:\\\\|\\|/)Users(?:\\\\|\\|/)[A-Za-z0-9_.-]+", re.IGNORECASE)
RE_POSIX_USER_HOME = re.compile(r"/(?:home|Users)/[A-Za-z0-9_.-]+(?=[/\\])")


def infer_repo_root(paths, explicit_root=None):
    """Resolve repository root via explicit flag or git rev-parse."""
    if explicit_root:
        return pathlib.Path(explicit_root).resolve()
    probe = pathlib.Path(paths[0]).resolve() if paths else pathlib.Path.cwd()
    probe_dir = probe if probe.is_dir() else probe.parent
    try:
        out = subprocess.check_output(
            ["git", "rev-parse", "--show-toplevel"],
            cwd=str(probe_dir),
            stderr=subprocess.PIPE,
            universal_newlines=True,
            encoding="utf-8",
            errors="replace",
        ).strip()
        if out:
            return pathlib.Path(out).resolve()
    except Exception:
        pass
    return probe_dir


def load_secrets_config(repo_root, custom_path=None):
    """Load forbidden tokens, patterns, and filenames from .secrets.local."""
    cfg_path = pathlib.Path(custom_path) if custom_path else (pathlib.Path(repo_root) / ".secrets.local")
    tokens = []
    patterns = []
    forbidden_names = {".secrets.local"}
    if not cfg_path.is_file():
        print(f"[*] No local secrets config found at {cfg_path.name}; using generic scrubbing rules.")
        return tokens, patterns, forbidden_names

    data = json.loads(cfg_path.read_text(encoding="utf-8"))
    raw_tokens = [t.strip() for t in data.get("forbidden_tokens", []) if isinstance(t, str) and t.strip()]
    for tok in sorted(set(raw_tokens), key=len, reverse=True):
        rx = re.compile(rf"\b{re.escape(tok)}\b", re.IGNORECASE) if tok.isalnum() else re.compile(re.escape(tok), re.IGNORECASE)
        tokens.append(rx)

    for item in data.get("forbidden_patterns", []):
        if isinstance(item, str) and item.strip():
            patterns.append((re.compile(item.strip(), re.IGNORECASE), None))
        elif isinstance(item, dict) and item.get("pattern"):
            flags = re.IGNORECASE if item.get("case_insensitive", True) else 0
            patterns.append((re.compile(item["pattern"], flags), item.get("replacement")))

    for fname in data.get("forbidden_filenames", []):
        if isinstance(fname, str) and fname.strip():
            forbidden_names.add(fname.strip())

    print(
        f"[*] Loaded local secrets config ({cfg_path.name}): "
        f"{len(tokens)} token(s), {len(patterns)} pattern(s), {len(forbidden_names)} forbidden filename(s)."
    )
    return tokens, patterns, forbidden_names


def parse_json_key_overrides(items):
    """Parse --json-key KEY=VALUE arguments into (raw_val_str, set) overrides."""
    overrides = {}
    for item in items or []:
        if "=" not in item:
            raise ValueError(f"Invalid --json-key '{item}'; expected KEY=VALUE")
        k, v = item.split("=", 1)
        k_clean = k.strip().lower()
        if not k_clean:
            raise ValueError(f"Empty key in --json-key '{item}'")
        overrides[k_clean] = v
    return overrides


def _coerce_override(raw_val, existing):
    if isinstance(existing, bool):
        low = raw_val.strip().lower()
        if low == "true":
            return True
        if low == "false":
            return False
    elif existing is None and raw_val.strip().lower() == "null":
        return None
    return raw_val


def scrub_json_obj(node, json_rules, json_overrides):
    """Recursively scrub matching keys in a parsed JSON object. Returns changed count."""
    changed = 0
    if isinstance(node, dict):
        for key in list(node.keys()):
            val = node[key]
            kl = key.lower()
            if kl in json_overrides and not isinstance(val, (dict, list)):
                target = _coerce_override(json_overrides[kl], val)
                if val != target:
                    node[key] = target
                    changed += 1
            elif kl in json_rules and isinstance(val, str):
                target, allowed = json_rules[kl]
                if val not in allowed and val != target:
                    node[key] = target
                    changed += 1
            elif isinstance(val, (dict, list)):
                changed += scrub_json_obj(val, json_rules, json_overrides)
    elif isinstance(node, list):
        for item in node:
            if isinstance(item, (dict, list)):
                changed += scrub_json_obj(item, json_rules, json_overrides)
    return changed


def _sub_idempotent(rx, repl, text):
    count = 0
    def _fn(m):
        nonlocal count
        if m.group(0) == repl:
            return m.group(0)
        count += 1
        return repl
    return rx.sub(_fn, text), count

def build_repo_path_regexes(repo_name):
    """Build regexes matching repo-rooted absolute machine paths across OS/URI/JSON styles."""
    if not repo_name:
        return []
    esc = re.escape(repo_name)
    tail = rf"(?=(?:\\\\|\\|/|$|[\"\'\s,;)]))"
    win_or_uri = re.compile(
        rf"(?:[Ff][Ii][Ll][Ee]:///)?[A-Za-z]:(?:\\\\|\\|/)Users(?:\\\\|\\|/)[^\\/\r\n\"\']+?(?:(?:\\\\|\\|/)[^\\/\r\n\"\']+?)*?(?:\\\\|\\|/){esc}{tail}"
    )
    posix = re.compile(
        rf"(?:[Ff][Ii][Ll][Ee]://)?/(?:home|Users)/[^/\r\n\"\']+?(?:/[^/\r\n\"\']+?)*/{esc}{tail}"
    )
    return [win_or_uri, posix]


def scrub_text(text, is_json, ctx):
    """Apply Layers A (JSON), B (.secrets.local), and C (generic/paths). Returns (new_text, counts)."""
    counts = {"json_keys": 0, "local_secrets": 0, "generic_secrets": 0, "user_paths": 0}
    out = text

    if is_json:
        newline = "\r\n" if "\r\n" in out else "\n"
        try:
            parsed = json.loads(out)
            n = scrub_json_obj(parsed, DEFAULT_JSON_RULES, ctx["json_overrides"])
            if n > 0:
                counts["json_keys"] += n
                compact = "\n" not in out.strip()
                serialized = json.dumps(parsed, separators=(",", ":")) if compact else (json.dumps(parsed, indent=2) + "\n")
                if newline == "\r\n":
                    serialized = serialized.replace("\n", "\r\n")
                out = serialized
        except Exception:
            pass

    for rx in ctx["local_tokens"]:
        out, n = _sub_idempotent(rx, ctx["placeholder"], out)
        counts["local_secrets"] += n
    for rx, custom_repl in ctx["local_patterns"]:
        repl = custom_repl if custom_repl is not None else ctx["placeholder"]
        out, n = _sub_idempotent(rx, repl, out)
        counts["local_secrets"] += n
    for rx, repl in ((RE_PEM_BLOCK, "<REDACTED_PRIVATE_KEY>"), (RE_PEM_LINE, "<REDACTED_PRIVATE_KEY>"),
                     (RE_GITHUB_PAT, "<REDACTED_GITHUB_TOKEN>"), (RE_AWS_KEY, "<REDACTED_AWS_KEY>")):
        out, n = _sub_idempotent(rx, repl, out)
        counts["generic_secrets"] += n
    def _inline_sub(rx, placeholder_val, s):
        hits = 0
        def _fn(m):
            nonlocal hits
            hits += 1
            return m.group(1) + placeholder_val + m.group(3)
        return rx.sub(_fn, s), hits
    out, n1 = _inline_sub(RE_INLINE_WIFI_PASS, "Your_PASSWORD", out)
    out, n2 = _inline_sub(RE_INLINE_WIFI_SSID, "Your_SSID", out)
    counts["generic_secrets"] += (n1 + n2)
    for rx in ctx["repo_path_regexes"]:
        out, n = _sub_idempotent(rx, ctx["repo_label"], out)
        counts["user_paths"] += n
    for rx, repl in ((RE_URI_USER_HOME, "file:///<USER_HOME>"), (RE_WIN_USER_HOME, "<USER_HOME>"),
                     (RE_POSIX_USER_HOME, "<USER_HOME>")):
        out, n = _sub_idempotent(rx, repl, out)
        counts["user_paths"] += n
    return out, counts


def iter_targets(paths, forbidden_names, out_dir=None):
    """Yield (src_file, dst_rel_path) for each non-skipped file under input paths."""
    multi = len(paths) > 1
    out_resolved = pathlib.Path(out_dir).resolve() if out_dir else None
    for raw_p in paths:
        p = pathlib.Path(raw_p).resolve()
        if not p.exists():
            raise FileNotFoundError(f"Path not found: {raw_p}")
        if out_resolved is not None and (out_resolved == p or (p.is_dir() and p in out_resolved.parents)):
            raise ValueError("--out-dir cannot be equal to or inside an input directory")
        if p.is_file():
            if p.name in DEFAULT_SKIP_FILENAMES or p.name in forbidden_names:
                continue
            yield p, pathlib.Path(p.name)
        else:
            for dirpath, dirnames, filenames in os.walk(p):
                dirnames[:] = sorted(d for d in dirnames if d != ".git")
                for fname in sorted(filenames):
                    if fname in DEFAULT_SKIP_FILENAMES or fname in forbidden_names:
                        continue
                    fp = pathlib.Path(dirpath) / fname
                    rel = fp.relative_to(p)
                    dst_rel = (pathlib.Path(p.name) / rel) if multi else rel
                    yield fp, dst_rel


def process_paths(args):
    """Run scrubbing pipeline across requested paths. Returns summary dict."""
    paths = args.paths
    repo_root = infer_repo_root(paths, args.repo_root)
    local_tokens, local_patterns, forbidden_names = load_secrets_config(repo_root, args.secrets_config)

    text_exts = set(DEFAULT_TEXT_EXTS)
    if args.ext:
        for e in args.ext.split(","):
            ec = e.strip().lower()
            if ec:
                text_exts.add(ec if ec.startswith(".") else f".{ec}")

    ctx = {
        "local_tokens": local_tokens,
        "local_patterns": local_patterns,
        "placeholder": args.placeholder,
        "repo_label": args.repo_label,
        "repo_path_regexes": build_repo_path_regexes(repo_root.name),
        "json_overrides": parse_json_key_overrides(args.json_key),
    }

    write_mode = "out_dir" if args.out_dir else ("in_place" if args.in_place else "dry_run")
    if write_mode == "dry_run" and not args.dry_run:
        print("[*] Dry-run preview mode (pass --in-place or --out-dir <DIR> to write changes).")

    stats = {"scanned_text": 0, "copied_binary": 0, "modified": 0, "skipped_forbidden": 0}
    out_root = pathlib.Path(args.out_dir).resolve() if args.out_dir else None

    for src_fp, dst_rel in iter_targets(paths, forbidden_names, args.out_dir):
        ext = src_fp.suffix.lower()
        try:
            rel_display = str(src_fp.relative_to(repo_root))
        except ValueError:
            rel_display = str(dst_rel)

        if ext in text_exts:
            stats["scanned_text"] += 1
            raw = src_fp.read_text(encoding="utf-8", errors="replace")
            scrubbed, counts = scrub_text(raw, ext == ".json", ctx)
            total_hits = sum(counts.values())
            if total_hits > 0:
                stats["modified"] += 1
                summary = ", ".join(f"{k}={v}" for k, v in counts.items() if v > 0)
                tag = "DRY-RUN" if write_mode == "dry_run" else "SCRUBBED"
                print(f"  [{tag}] {rel_display} ({summary})")
            if write_mode == "in_place" and total_hits > 0:
                src_fp.write_text(scrubbed, encoding="utf-8")
            elif write_mode == "out_dir":
                dst = out_root / dst_rel
                dst.parent.mkdir(parents=True, exist_ok=True)
                dst.write_text(scrubbed, encoding="utf-8")
        elif write_mode == "out_dir":
            stats["copied_binary"] += 1
            dst = out_root / dst_rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(src_fp, dst)

    print(
        f"[OK] Scanned {stats['scanned_text']} text file(s), modified {stats['modified']}, "
        f"copied {stats['copied_binary']} asset file(s)."
    )
    return stats


def run_self_test():
    """Verify JSON, local token, generic secret, path, out-dir, and zero-leak guarantees."""
    with tempfile.TemporaryDirectory() as tmp:
        root = pathlib.Path(tmp) / "DemoRepo"
        char_dir = root / "characterization"
        bench = char_dir / "run1"
        bench.mkdir(parents=True)
        out_dir = pathlib.Path(tmp) / "clean_export"
        tok, wpass, aws_tok = "SecretCall" + "Sign99", "Super" + "SecretPass42", "AKIA" + "0123456789ABCDEF"
        win_path = "C:" + "\\Users\\" + "alice\\Documents\\DemoRepo\\logs\\s1.csv"
        uri_path = "file:///" + "C:/Users/" + "alice/Documents/DemoRepo/README.md"
        (root / ".secrets.local").write_text(json.dumps({"forbidden_tokens": [tok], "forbidden_filenames": [".secrets.local"]}), encoding="utf-8")
        (char_dir / ".secrets.local").write_text("{}", encoding="utf-8")
        (bench / "active_settings.json").write_text(json.dumps({"wifi_" + "ssid": "HomeLab", "wifi_" + "password": wpass, "cc": 1600, "arr": [1, 2]}, separators=(",", ":")), encoding="utf-8")
        (bench / "notes.txt").write_text(f"token={tok}\naws={aws_tok}\npath={win_path}\nuri={uri_path}\n", encoding="utf-8")
        buf, old_out = io.StringIO(), sys.stdout
        try:
            sys.stdout = buf
            parser = build_parser()
            s1 = process_paths(parser.parse_args([str(char_dir), "--repo-root", str(root), "--out-dir", str(out_dir)]))
            assert s1["modified"] == 2 and not (out_dir / ".secrets.local").exists()
            exp_cfg = (out_dir / "run1" / "active_settings.json").read_text(encoding="utf-8")
            assert "\n" not in exp_cfg.strip()
            parsed_cfg = json.loads(exp_cfg)
            assert parsed_cfg["wifi_" + "password"] == "Your_PASSWORD" and parsed_cfg["cc"] == 1600 and parsed_cfg["arr"] == [1, 2]
            exp_txt = (out_dir / "run1" / "notes.txt").read_text(encoding="utf-8")
            assert tok not in exp_txt and aws_tok not in exp_txt and "alice" not in exp_txt
            assert "<REPO_ROOT>\\logs\\s1.csv" in exp_txt and "<REPO_ROOT>/README.md" in exp_txt
            assert process_paths(parser.parse_args([str(out_dir), "--repo-root", str(root), "--dry-run"]))["modified"] == 0
        finally:
            sys.stdout = old_out
        captured = buf.getvalue()
        for secret in (tok, wpass, aws_tok, "alice", "HomeLab"):
            assert secret not in captured, f"Secret leaked to stdout: {secret}"

    print("[PASS] redact_dataset.py self-test suite passed (0 secret leaks, idempotent).")
    return 0


def build_parser():
    p = argparse.ArgumentParser(description="Scrub credentials, local secrets, and machine paths from shared datasets.")
    p.add_argument("paths", nargs="*", help="Files or directories to scrub.")
    mode = p.add_mutually_exclusive_group()
    mode.add_argument("--dry-run", action="store_true", help="Preview changes without modifying files (default).")
    mode.add_argument("--in-place", action="store_true", help="Modify files in place.")
    mode.add_argument("--out-dir", help="Copy and scrub files into an output directory.")
    p.add_argument("--repo-root", help="Repository root for .secrets.local lookup and repo path labeling.")
    p.add_argument("--secrets-config", help="Explicit .secrets.local JSON config file path.")
    p.add_argument("--repo-label", default="<REPO_ROOT>", help="Replacement label for repo-rooted paths.")
    p.add_argument("--placeholder", default="<REDACTED>", help="Default replacement for .secrets.local matches.")
    p.add_argument("--json-key", action="append", default=[], help="Extra JSON key replacement rule as KEY=VALUE.")
    p.add_argument("--ext", default="", help="Comma-separated extra text extensions to scrub.")
    p.add_argument("--self-test", action="store_true", help="Run built-in self-test suite and exit.")
    return p


def main():
    print(f"=== {__filename__} {__version__} ===")
    parser = build_parser()
    args = parser.parse_args()
    if args.self_test:
        return run_self_test()
    if not args.paths:
        parser.error("Provide at least one file/directory path, or pass --self-test.")
    process_paths(args)
    return 0


if __name__ == "__main__":
    sys.exit(main())
