# Field Instrument Canonical Project Template (`v1.0`)

**Applies To:** All ESP32-S3 field instruments built on `Field_Instrument_Core >= v1.4.0` (`RTK_Rover`, `Differential_Pressure_Meter`, `Magnetic_Field_Scanner`, and future instruments).  
**Starter Kit:** [`../extras/project_template/`](../extras/project_template/) | **UI Standard:** [`ui_design_standard.md`](ui_design_standard.md)

---

## 1. Standard Repository Layout

```text
<Instrument_Name>/
+-- <Instrument_Name>.ino          # Thin setup()/loop() orchestrator (< 600-800 lines target)
+-- user_config.h                  # SemVer (FIRMWARE_VERSION, FW_SEMVER, APP_ID), board pins, tuning
+-- lv_conf.h                      # Standardized LVGL v9 config (LV_USE_FLOAT 0)
+-- README.md                      # Badges, hardware summary, UI overview, build/upload commands
+-- CHANGELOG.md                   # Keep a Changelog + SemVer entries
+-- CONTRIBUTING.md                # Pure ASCII, DRAM0 <= 25%, zero-warning & security rules
+-- LICENSE                        # GPLv3 or MIT
+-- .gitignore                     # Ignores build/, .agents/, GEMINI.md, .secrets.local, test/, *.pdf
+-- .gitattributes                 # LF line endings for C/C++/Python/MD/JSON/SH
+-- sample.secrets.local           # Copy to .secrets.local for local private tokens/patterns
+-- src/
|   +-- <app>_api.h                # Shared cross-task structs, snapshots, request queues
|   +-- diag/                      # fic_cmd_router, HEALTH JSON ext, fic_ui_sim actions
|   +-- display/ (or lvgl_port/)   # Board display/touch glue + LVGL port wrappers
|   +-- ui/                        # Modular per-tile LVGL UI files (<= 800 lines each)
|   +-- sensors/                   # Instrument-specific sensor drivers & fusion
|   +-- settings_manager/          # Atomic JSON persistence (.tmp/.bak) + 5s loop() debounce
|   +-- storage/                   # SD/FFat CSV/snapshot logging & space helpers
+-- docs/
|   +-- project_overview.md        # Master architecture, dual-core map, memory budget
|   +-- user_manual.md             # Field operation, UI tiles, Web Portal v2, settings.json table
|   +-- critical_design_review.md  # Hardware/firmware CDR & hazard analysis
|   +-- project_retrospective.md   # Lessons learned & architectural decisions
|   +-- images/                    # UI screenshots & hardware photos (scaled via scale_images.py)
|   +-- mechanical/                # CAD scripts, STEP/DXF exports, previews
|   +-- plans/                     # Active & archived multi-phase plans (archive/)
|   +-- schematics/                # Wiring diagrams & power budget
+-- examples/
|   +-- settings.sample.json       # Clean placeholder config (zero real credentials)
|   +-- sample_<data>.csv          # Fictional regression/demo dataset
+-- scripts/
|   +-- README.md                  # Script index with independent SemVer versions
|   +-- check_secrets.py           # Pre-push secret & privacy scanner (origin/main / @{u} aware)
|   +-- install_git_hooks.py       # Installs .git/hooks/pre-push
|   +-- test_<app>_math.py         # Offline host unit tests for core algorithms
|   +-- analyze_<app>_log.py       # Instrument-specific log/CSV analysis tool
+-- (.agents/, GEMINI.md, .secrets.local, build/, test/)  # Strictly local & .gitignore'd
```

---

## 2. Branch, Build & Toolchain Policy

* **Default Branch (`main`):** Every repository uses `main` as its primary branch (`origin/main`).
* **Primary Verified Build System (`arduino-cli`):**
  * Standard FQBN: `esp32:esp32:esp32s3:UploadSpeed=921600,USBMode=hwcdc,CDCOnBoot=cdc,PSRAM=opi,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB` (`esp32:3.3.12`, `--warnings default` -> `0` warnings).
  * Use `libraries/Field_Instrument_Core/extras/ci_compile_all.ps1 -Target <Target> -Jobs 1 -ExportDir libraries/Field_Instrument_Core/build_artifacts` to compile, export `.ino.bin` + `.ota.json` manifests (`FIC_DEFINE_OTA_TAG`), and throttle build parallelism cleanly on thermal/memory-limited hosts.
  * Keep modular `src/`, `user_config.h`, and `lv_conf.h` layout cleanly portable for future `pioarduino` or ESP-IDF adoption, but **do not** leave unmaintained root `platformio.ini` or unused partition CSV files in public repos.
* **Line Endings (`.gitattributes`):** Enforce `eol=lf` across `.ino`, `.c`, `.cpp`, `.h`, `.py`, `.md`, `.json`, and `.sh` so Windows/Linux commits stay diff-clean without CRLF churn.

---

## 3. Shared Script Ownership vs. Instrument-Local Scripts

| Location | Belongs Here | Examples |
| :--- | :--- | :--- |
| `Field_Instrument_Core/extras/tools/` | Reusable cross-instrument hardware, OTA, CLI, and doc/media tools | `fic_debug_cli.py`, `fic_ota_push.py`, `md_to_pdf.py`, `scale_images.py`, `e220/*`, `um98x/*` |
| `Field_Instrument_Core/extras/project_template/` | Canonical starter configs & security hooks synced verbatim into repos | `.gitignore`, `.gitattributes`, `check_secrets.py`, `install_git_hooks.py`, `sample.secrets.local` |
| `<Instrument>/scripts/` | Instrument-coupled daemons, math/calibration solvers, log analyzers, unit tests | `e220_pacer.py`, `cogo_solver.py`, `calibrate_wand.py`, `test_dpm_math.py`, `analyze_dpm_log.py` |
| `Field_Instrument_Reference/` | Vendor PDFs, datasheets, schematics, third-party articles (zero executable code) | `datasheets/`, `articles/` |

Every Python script defines independent `__filename__` / `__version__` SemVer headers and prints `=== {__filename__} {__version__} ===` at startup.

---

## 4. Security, Privacy & Pre-Push Onboarding Checklist

1. Copy [`../extras/project_template/sample.secrets.local`](../extras/project_template/sample.secrets.local) to `.secrets.local` (already `.gitignore`'d) and add any private SSIDs, callsigns, coordinates, or local paths.
2. Run `python scripts/install_git_hooks.py` once after cloning to activate `.git/hooks/pre-push`.
3. Never commit `.agents/`, `GEMINI.md`, generated binary PDFs (`docs/pdfs/*.pdf`), raw bench logs with private Wi-Fi/coordinates, or `settings.json` containing real credentials.
4. Before staging bench/characterization datasets, triage bundles, or example configs, preview and scrub them via `python ../libraries/Field_Instrument_Core/extras/tools/redact_dataset.py <path> --dry-run` (then `--in-place` or `--out-dir <DIR>`).
5. Keep `python scripts/check_secrets.py` returning `[PASS] 100% CLEAN` before every push.

---

## 5. Tiered Documentation Sync Cadence

* **Patch (`vX.Y.Z`):** Update `CHANGELOG.md`, `README.md` version badge, and any directly affected domain reference doc (`user_manual.md` if user behavior changed).
* **Minor (`vX.Y.0`) / Architectural Change:** Also synchronize `docs/project_overview.md` and `docs/user_manual.md` (plus `critical_design_review.md`, `project_retrospective.md`, or active `docs/plans/plan_*.md`).
* **Local AI Context (`.agents/`, `GEMINI.md`):** Strictly `.gitignore`'d; never track inside public `docs/`.
