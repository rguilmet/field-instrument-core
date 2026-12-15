# Plan 2: Field Instrument Canonical Project Template & Cross-Repo Alignment

> [!NOTE]
> **Status:** COMPLETE (All Phases 2.1 - 2.3 Verified)  
> **Document Version:** `1.3.0`  
> **Target Repositories:**  
> - `Field_Instrument_Core` (`v1.4.0` template specification + starter scaffold under `extras/project_template/`)  
> - `Magnetic_Field_Scanner` (`v6.2.1` security hooks, privacy cleanup, `docs/` & `scripts/` alignment)  
> - `RTK_Rover` (`v0.16.0` `master -> main` branch standardization, LF line-ending & root hygiene)  
> - `Differential_Pressure_Meter` (`v0.3.1 -> v0.3.2` `src/diag/` extraction + `docs/project_retrospective.md`)  
> **Related Architecture:** [`plan_1_web_portal_ota_and_power.md`](plan_1_web_portal_ota_and_power.md) (`COMPLETE`) | [`../../../AGENTS.md`](../../../AGENTS.md)

---

## 1. Executive Summary, Toolchain Policy & Current-State Comparison

### 1.1 Architectural Objective
Now that `Field_Instrument_Core` (`v1.4.0`), `Magnetic_Field_Scanner` (`v6.2.1`), `RTK_Rover` (`v0.16.0`), and `Differential_Pressure_Meter` (`v0.3.1`) share unified observability, storage, power, Web Portal v2, and Wi-Fi OTA foundations, this plan aligns their repository layouts, Git branch conventions, security hooks, and documentation around a single **Canonical Field Instrument Project Template (`v1.0`)** stored in `Field_Instrument_Core`.

### 1.2 Toolchain Policy (`arduino-cli` Primary, Portable Layout)
* **Primary Verified Build System:** Continue standardizing on **`arduino-cli`** (`esp32:3.3.12`, `PSRAM=opi`, `PartitionScheme=app3M_fat9M_16MB`) orchestrated via `libraries/Field_Instrument_Core/extras/ci_compile_all.ps1` (`-Jobs 1` on older thermal/memory-constrained hosts) so every community builder and CI run uses one tested toolchain.
* **Portability Preserved:** Maintain modular `src/`, `user_config.h`, `lv_conf.h`, and `Field_Instrument_Core/library.properties` structure for seamless future adoption of `pioarduino` (`framework = arduino, espidf`) or ESP-IDF if custom `sdkconfig` flags or USB-JTAG breakpoint debugging are needed later.
* **Retire Stale Configs:** Remove untested root `platformio.ini` and `custom_large_partitions.csv` files so contributors are not misled by unmaintained build configurations.

### 1.3 Current Repository Comparison Matrix

| Aspect | `RTK_Rover` (`218` tracked) | `Differential_Pressure_Meter` (`52` tracked) | `Magnetic_Field_Scanner` (`294` tracked) | `Field_Instrument_Core` (`140` tracked) |
| :--- | :--- | :--- | :--- | :--- |
| **Default Branch** | `master` *(target: `main`)* | `main` | `main` | `main` |
| **Security Scanner & Hook** | Yes (`check_secrets.py v1.1.1`, `pre-push` installed) | Yes (`check_secrets.py v1.0.0`, `pre-push` installed) | **Missing** (no `check_secrets.py`, no `pre-push`) | Yes (`check_secrets.py v1.0.0`, `pre-push` installed) |
| **Local AI / Context Files** | `.gitignore`'d (`.agents/`, `GEMINI.md`) | `.gitignore`'d (`.agents/`, `GEMINI.md`) | **Tracked in `docs/`** (`session_handoff.md`, `hyper-context-anchor.md`) | N/A |
| **Root Configs / Obsolete** | `settings.json`, `waypoints.csv`, `custom_large_partitions.csv` | `settings.json` | `settings.json`, `calibration.json`, `custom_large_partitions.csv`, `platformio.ini` | `library.properties` |
| **`src/` Structure** | `13` modules + `rover_api.h` + `src/diag/` + `src/storage/` | `9` modules + `dpm_api.h` + `src/storage/` *(CLI/diag still in `.ino`)* | `6` modules + `mfs_api.h` + `src/diag/` *(`src/data_logger/` legacy name)* | `14` Core subsystems |
| **`docs/` Structure** | `benchmarks/`, `images/`, `mechanical/`, `plans/`, `schemas/`, `schematics/`, `test_results/` *(plus 11-line `docs/e220-reference.md` pointer stub -- keep)* | `images/`, `mechanical/`, `plans/`, `schematics/` *(missing `project_retrospective.md`)* | `electrical/` *(rename to `schematics/`)*, `pdfs/` *(15 tracked binary PDFs -- untrack)*, `images/`, `mechanical/`, `plans/`, `reports/` | `plans/`, shared `e220-reference.md`, protocol & CLI specs |
| **Sample Data & Scripts Docs** | `examples/` + `scripts/README.md` + math tests | `examples/` + `scripts/README.md` + math tests | **No `examples/`**, **no `scripts/README.md`**, raw bench hits in `characterization/` | `examples/CoreSmoke_35B/`, `extras/unit_tests/` |

*(Note: [`RTK_Rover/docs/e220-reference.md`](../../../RTK_Rover/docs/e220-reference.md) is already a clean 11-line pointer stub linking to [`Field_Instrument_Core/docs/e220-reference.md`](../e220-reference.md); retain it intact so existing external links remain valid.)*

---

## 2. Canonical Field Instrument Project Template (`v1.0`)

```text
<Instrument_Name>/
+-- <Instrument_Name>.ino          # Thin setup()/loop() orchestrator (< 600-800 lines target)
+-- user_config.h                  # SemVer (FIRMWARE_VERSION, FW_SEMVER, APP_ID), board pins, tuning
+-- lv_conf.h                      # Standardized LVGL v9 config (LV_USE_FLOAT 0)
+-- README.md                      # Badges, hardware summary, UI overview, build/upload commands
+-- CHANGELOG.md                   # Keep a Changelog + SemVer
+-- CONTRIBUTING.md                # Pure ASCII, DRAM0 <= 25%, zero-warning standards
+-- LICENSE                        # GPLv3 or MIT
+-- .gitignore                     # Ignores build/, .agents/, GEMINI.md, .secrets.local, test/, *.pdf
+-- .gitattributes                 # Consistent LF line endings for C/C++/Python/MD
+-- sample.secrets.local           # Template for local private token patterns
+-- src/
|   +-- <app>_api.h                # Shared cross-task structs, snapshots, request queues
|   +-- diag/                      # fic_cmd_router, health JSON ext, fic_ui_sim actions
|   +-- display/ (or lvgl_port/)   # Board display/touch glue + LVGL port wrappers
|   +-- ui/                        # Modular per-tile LVGL UI files (<= 800 lines each)
|   +-- sensors/                   # Instrument-specific sensor drivers & fusion
|   +-- settings_manager/          # Atomic JSON persistence (.tmp/.bak) + 5s loop() debounce
|   +-- storage/                   # SD/FFat CSV/snapshot logging & space helpers
+-- docs/
|   +-- project_overview.md        # Master architecture, dual-core map, memory budget
|   +-- user_manual.md             # Field operation, UI tiles, Web Portal v2, settings.json table
|   +-- critical_design_review.md  # Hardware/firmware CDR & hazard analysis
|   +-- project_retrospective.md   # Lessons learned & design decisions
|   +-- images/                    # UI screenshots & hardware photos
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

### 2.2 Shared Script Promotion & Ownership Matrix

Per [`AGENTS.md`](../../../AGENTS.md), generic cross-project tooling belongs in `Field_Instrument_Core`, while instrument-coupled daemons, math/calibration pipelines, and log analyzers stay inside each instrument repo's `scripts/` folder:

| Script | Current Home | Target Home | Action & Rationale |
| :--- | :--- | :--- | :--- |
| **`md_to_pdf.py`** | `Magnetic_Field_Scanner/scripts/` | **`Field_Instrument_Core/extras/tools/md_to_pdf.py`** | **Promote & generalize:** Add `__filename__` / `__version__` (`v1.0.0`) banner and `--out-dir` flag for on-demand PDF export into `.gitignore`'d folders across any instrument repo. |
| **`scale_images.py`** | `Magnetic_Field_Scanner/scripts/` | **`Field_Instrument_Core/extras/tools/scale_images.py`** | **Promote & generalize:** Add `__filename__` / `__version__` (`v1.0.0`) banner and `--dir`, `--max-size`, `--threshold-mb` CLI flags instead of hardcoded `docs/images`. |
| **`redact_dataset.py`** | Phase 2.2 one-off scrubber | **`Field_Instrument_Core/extras/tools/redact_dataset.py`** | **New shared tool (`v1.0.0`):** Reusable CLI (`--dry-run`, `--in-place`, `--out-dir`, `--self-test`) scrubbing JSON credentials, `.secrets.local` tokens/patterns, and local machine paths across future shared bench/characterization datasets. |
| **`check_secrets.py`** (`v1.2.0`) | Divergent copies (`RTK`, `DPM`, `FIC`) | **`Field_Instrument_Core/extras/project_template/scripts/`** *(synced identically to each repo's `scripts/`)* | **Unify:** Replace hardcoded `origin/master` vs. `origin/main` with dynamic `@{u}` tracking ref (`origin/main` fallback) and sync identically so standalone GitHub clones keep working pre-push checks without drift. |
| **`install_git_hooks.py`** (`v1.2.0`) | Separate copies (`RTK`, `DPM`) | **`Field_Instrument_Core/extras/project_template/scripts/`** *(synced identically to each repo's `scripts/`)* | **Unify:** Sync identical hook installer across all 4 repos. |
| `fic_debug_cli.py`, `fic_ota_push.py`, `e220/*`, `um98x/*` | `Field_Instrument_Core/extras/tools/` | **`Field_Instrument_Core/extras/tools/`** | **Keep:** Already shared in `FIC`. |
| **`RTK_Rover` domain scripts** (`e220_pacer.py`, `set_e220_power.py`, `stage2_bench_verify.py`, `cogo_solver.py`, `kml_to_waypoints.py`, `validate_waypoints.py`, `generate_wiring_diagrams.py`, `generate_rf_heatmap_kml.py`, `analyze_*.py`, `test_*.py`, `verify_g1_outdoor_soak.py`, `convert_deeds_to_markdown.py`) | `RTK_Rover/scripts/` | **`RTK_Rover/scripts/`** | **Keep local:** Tied strictly to `RTK_Rover` LoRa macro-cycles, wiring, or cadastral COGO workflows. |
| **`MFS` domain scripts** (`analyze_log.py`, `analyze_scan.py`, `calibrate_wand.py`, `calibration_analysis.py`, `characterize_system.py`, `generate_plots.py`, `plot_*.py`, `visualize_3d.py`) | `Magnetic_Field_Scanner/scripts/` | **`Magnetic_Field_Scanner/scripts/`** | **Keep local:** Tied strictly to RM3100 gradiometer calibration and magnetic saturation plots. |
| **`DPM` domain scripts** (`analyze_dpm_log.py`, `test_dpm_math.py`) | `Differential_Pressure_Meter/scripts/` | **`Differential_Pressure_Meter/scripts/`** | **Keep local:** Tied strictly to `SDP810` / `VEML7700` / `AS7341` math and CSV logs. |

---

## 3. Phased Execution Plan

### Phase 2.1 -- Canonical Template Spec & Starter Scaffold (`Field_Instrument_Core`)
**Model / Effort:** `Orchestrator Neon (High)` (`gemini-4-neon`) | **Escalate (2-strike):** `Orchestrator Carbon` or `Orchestrator Opus`

1. **Author `docs/project_template.md` & `docs/ui_design_standard.md`:**
   * Document the canonical folder structure (`Section 2`), `main` default branch policy, `arduino-cli` + `app3M_fat9M_16MB` build/export standard, `.gitattributes` LF rules, tiered documentation cadence, and pre-push security gate requirements in `docs/project_template.md`.
   * Document the Field Instrument LVGL v9 UI Design Standard in `docs/ui_design_standard.md` (`< Prev | Title (Tap = Home) | Next >` with `LV_ANIM_OFF` default vs. narrow-wand `<= 200 px` swipe exception; charcoal dark surfaces `#121417`/`#181C22`/`#1E2229`/`#1C2128`/`#28323E`/`#00D8FF`; `RTK_Rover` stateful button colors `#107C41`/`#1B6CA8`/`#D97706`/`#7C3AED`/`#991B1B`/`#E040FB`; Pure 7-bit ASCII & `LV_USE_FLOAT = 0` `snprintf()`; `LV_LABEL_LONG_SCROLL_CIRCULAR` marquees; `fic_ui_attach_scroll_indicators()` chevrons; `lv_layer_top()` `REM`, `LOW BAT`/`CRIT BAT`, and Auto-Off overlays; `>= 40-44 px` touch targets / `38 px` narrow; PSRAM scoping & change-detecting setters). *(Existing working UIs on `MFS`, `DPM`, and `RTK_Rover` are NOT rewritten in Plan 2.)*
2. **Create `extras/project_template/` Starter Kit & Promote Shared Scripts (`extras/tools/`):**
   * Provide canonical starter templates in `extras/project_template/` for `.gitignore`, `.gitattributes`, `CONTRIBUTING.md`, `sample.secrets.local`, `examples/settings.sample.json`, `scripts/check_secrets.py` (`v1.2.0`, dynamically resolving upstream `@{u}` with `origin/main` fallback), `scripts/install_git_hooks.py` (`v1.2.0`), and starter `README.md` / `CHANGELOG.md` (and sync `Field_Instrument_Core/scripts/check_secrets.py` to `v1.2.0`).
   * Promote `md_to_pdf.py` (`v1.0.0`, `--out-dir` flag) and `scale_images.py` (`v1.0.0`, `--dir`, `--max-size`, `--threshold-mb` flags) from `Magnetic_Field_Scanner/scripts/` into `Field_Instrument_Core/extras/tools/`, and document them in `extras/tools/README.md`.
   * Verify `Field_Instrument_Core/.gitignore` keeps `build_artifacts/` ignored while allowing `extras/project_template/` tracked cleanly.
3. **Run Gate `A1` & Release (`Field_Instrument_Core`):**
   * Run `python extras/unit_tests/run_tests.py`, `python -m py_compile` on promoted tools & template scripts, and `python scripts/check_secrets.py` inside `Field_Instrument_Core`.
   * Commit and push to `origin/main`.

> **[MODEL / EFFORT CHECKPOINT]** Before Phase 2.2, switch UI selector to **`Orchestrator Neon (Medium)`** (or `claude-sonnet-5-5`).

---

### Phase 2.2 -- `Magnetic_Field_Scanner` Security, Privacy & Structure Alignment
**Model / Effort:** `Orchestrator Neon (Medium)` (or `claude-sonnet-5-5`) | **Escalate (2-strike):** `Orchestrator Neon (High)` -> `Orchestrator Carbon` / `Orchestrator Opus`

1. **Install Pre-Push Security Tooling (`Magnetic_Field_Scanner`):**
   * Copy canonical `scripts/check_secrets.py`, `scripts/install_git_hooks.py`, and `sample.secrets.local` from `Field_Instrument_Core/extras/project_template/`.
   * Run `python scripts/install_git_hooks.py` and verify `.git/hooks/pre-push` is installed.
2. **Private/AI Context Hygiene & Binary PDF Cleanup:**
   * Move `docs/session_handoff.md` and `docs/hyper-context-anchor.md` out of tracked `docs/` into `.gitignore`'d `.agents/` (`git rm --cached` + file move).
   * Untrack the 15 generated binary PDFs under `docs/pdfs/` (`git rm --cached`) and add `docs/pdfs/` + `*.pdf` to `.gitignore` (on-demand PDF export uses shared `Field_Instrument_Core/extras/tools/md_to_pdf.py`).
   * Update `.gitignore` & `.gitattributes` to match the canonical template (`build/`, `.agents/`, `GEMINI.md`, `.secrets.local`, `test/`, `docs/pdfs/`).
3. **Remediate Legacy `characterization/` Secret-Scan Hits:**
   * Redact credentials/tokens inside tracked bench JSONs (`characterization/v3.6.27/active_settings.json` and `v5.1.3`/`v5.1.4` `settings.json`) or relocate raw bench dumps to a private sibling repo per user sign-off, ensuring `python scripts/check_secrets.py` exits `0` with `[PASS] 100% CLEAN`.
4. **Standardize Folders, Shared Scripts, Samples & Build Root:**
   * Rename `docs/electrical/` -> `docs/schematics/` and update all markdown references (`README.md`, `docs/project_overview.md`, `docs/folder_overview.md`, and plan docs).
   * Remove promoted `scripts/md_to_pdf.py` and `scripts/scale_images.py` from `Magnetic_Field_Scanner/scripts/` (pointing contributors to `Field_Instrument_Core/extras/tools/` in `scripts/README.md`).
   * Add `examples/` (`examples/settings.sample.json` + fictional magnetic scan CSV) and `scripts/README.md` indexing all remaining domain Python utilities with independent SemVer headers.
   * Remove stale `platformio.ini` and `custom_large_partitions.csv`, and update `README.md` build badge to `Arduino CLI`.
5. **Verify, Sync Docs, Commit & Push (`Magnetic_Field_Scanner`):**
   * Compile `Mfs` with `ci_compile_all.ps1 -Target Mfs -Jobs 1` (`0` warnings, static `DRAM0 <= 25%`).
   * Verify `python scripts/check_secrets.py` `[PASS] 100% CLEAN`, commit, and push to `origin/main`.

---

### Phase 2.3 -- `RTK_Rover` (`master -> main`) & `Differential_Pressure_Meter` (`src/diag/` Alignment)
**Model / Effort:** `Orchestrator Neon (Medium)` (or `claude-sonnet-5-5`) | **Escalate (2-strike):** `Orchestrator Neon (High)` -> `Orchestrator Carbon` / `Orchestrator Opus`

1. **`RTK_Rover` Branch Rename (`master -> main`) & Hygiene:**
   * Sync canonical `check_secrets.py` (`v1.2.0`) and `install_git_hooks.py` (`v1.2.0`) from `Field_Instrument_Core/extras/project_template/scripts/` into `RTK_Rover/scripts/` BEFORE switching branches so dynamic `@{u}` / `origin/main` comparison works cleanly in `.git/hooks/pre-push`.
   * Confirm `custom_large_partitions.csv` has zero active references and remove it cleanly; align `.gitattributes` LF rules to eliminate CRLF commit warnings; retain the `docs/e220-reference.md` redirect stub untouched.
   * Update documented `origin/master` references to `origin/main` across `RTK_Rover/docs/project_overview.md`, `RTK_Rover/GEMINI.md`, `RTK_Rover/.agents/session_handoff.md`, and workspace `AGENTS.md`.
   * Execute safe branch migration: `git branch -m master main`, `git push -u origin main`, change the GitHub repository default branch to `main`, run `git remote set-head origin -a`, verify `check_secrets.py` + pre-push hook cleanly, and delete remote `master` only after confirming `main` is default on GitHub.
2. **`Differential_Pressure_Meter` Structural Alignment (`v0.3.1 -> v0.3.2`):**
   * Sync canonical `check_secrets.py` (`v1.2.0`) and `install_git_hooks.py` (`v1.2.0`) into `Differential_Pressure_Meter/scripts/`.
   * Extract CLI commands, `HEALTH` JSON extension callback, and `kDpmUiActions` from `Differential_Pressure_Meter.ino` into `src/diag/dpm_diag.h` and `src/diag/dpm_diag.cpp` (matching `RTK_Rover/src/diag/` and `Magnetic_Field_Scanner/src/diag/` and bringing `.ino` under the `< 800` line target).
   * Bump `DPM_FIRMWARE_VERSION` to `"v0.3.2"` (`DPM_FW_SEMVER = "0.3.2"`), add `docs/project_retrospective.md`, and sync `CHANGELOG.md`, `README.md`, and `docs/project_overview.md`.
   * Compile `Dpm` with `ci_compile_all.ps1 -Target Dpm -Jobs 1` (`0` warnings, `DRAM0 <= 25%`), run `python scripts/test_dpm_math.py`, verify `python scripts/check_secrets.py` `[PASS] 100% CLEAN`, commit, and push to `origin/main`.
3. **Final Plan Sync (`Field_Instrument_Core`):**
   * Update `plan_2_repo_alignment_and_template.md` header status to `COMPLETE`, verify `git status` clean across all 4 repos, and commit/push `Field_Instrument_Core`.

---

## 4. Verification Gates & Acceptance Criteria

| Gate | Scope | Pass Criteria |
| :--- | :--- | :--- |
| **`A1` Template & Core Gate** | `Field_Instrument_Core` | `docs/project_template.md`, `docs/ui_design_standard.md`, `extras/project_template/`, and shared `extras/tools/{md_to_pdf.py,scale_images.py,redact_dataset.py}` present; `python extras/unit_tests/run_tests.py`, `py_compile`, and `check_secrets.py` pass `[PASS] 100% CLEAN`. |
| **`A2` Security & Pre-Push Hook Gate** | All 4 repos (`MFS`, `RTK`, `DPM`, `FIC`) | `.git/hooks/pre-push` active in every repo and `python scripts/check_secrets.py` reports `[PASS] 100% CLEAN` with zero tracked secrets or `.agents/`/`GEMINI.md` files. |
| **`A3` Branch & Link Integrity Gate** | `MFS`, `RTK`, `DPM` | `RTK_Rover` default branch migrated cleanly to `main` (local + GitHub `origin/main`); zero broken `docs/electrical/` or `docs/pdfs/` links in `MFS`; `DPM` `src/diag/` extracted cleanly. |
| **`A4` Sequential Firmware Build Gate** | `MFS`, `RTK`, `DPM` | `ci_compile_all.ps1 -Target <Mfs|Rover|Dpm> -Jobs 1` passes with `0` compiler warnings and static `DRAM0 <= 25%` (`< 80 KB`). |
| **`A5` Clean Repository Tree Gate** | All 4 repos | `git status --short` clean everywhere; no untracked `build/`, `build_artifacts/`, `.agents/`, `test/`, or `*.pdf` artifacts tracked in Git. |

---

## 5. Future Enhancement Placeholder (`Field_Instrument_Core v1.5.0`)

Reserved for the next `Field_Instrument_Core` minor release (`v1.5.0`) when bringing up Instrument #4 or during opportunistic UI maintenance:
* **`src/display/fic_ui_theme.h`:** Centralized color tokens (charcoal dark surfaces `#121417`/`#181C22`/`#1E2229`/`#1C2128`/`#28323E`, cyan accent `#00D8FF`, semantic stateful button tokens `#107C41`/`#1B6CA8`/`#D97706`/`#7C3AED`/`#991B1B`/`#E040FB`, and contrast text tiers `#FFFFFF`/`#E0E6ED`/`#CBD5E1`/`#64748B`).
* **Change-Detecting LVGL Property Setters (`fic_ui_widgets.{h,cpp}`):** Promote `DPM`'s zero-redundant-invalidation helpers (`fic_ui_set_label_text()`, `fic_ui_set_text_color()`, `fic_ui_set_bg_color()`, `fic_ui_set_border_color()`).
* **Reusable Chrome & Top-Layer Primitives (`fic_ui_widgets.{h,cpp}`):** Standardized `< Prev | Title (Tap = Home) | Next >` bottom navigation bar builder, `lv_layer_top()` `REM` border + pill widget, `LOW BAT` / `CRIT BAT` alert banner, and scrollable horizontal action row with `fic_ui_attach_scroll_indicators()`.

---

## 6. Execution & Verification Summary (`2026-12-14`)

| Repository | Release / Branch | Key Commits | Firmware Build (`-Jobs 1`, `0` Warnings) | `check_secrets.py v1.2.0` & Unit Tests |
| :--- | :--- | :--- | :--- | :--- |
| **`Field_Instrument_Core`** | `v1.4.0` (`main -> origin/main`) | `21be3f3` (Phase 2.1 template + promoted tools), `351d9c1` (`redact_dataset.py v1.0.0`) | `CoreSmoke_35B`: `1,768,991 B` (`56%`) Flash, `59,500 B` (`18%`) static `DRAM0` | `155` tracked files `[PASS] 100% CLEAN`; `run_tests.py v1.4.0` `5/5` + C++17 syntax PASS |
| **`Magnetic_Field_Scanner`** | `v6.2.1` (`main -> origin/main`) | `8bd106f` (Phase 2.2 cleanup, `docs/schematics/`, redacted `characterization/`, `examples/`) | `Mfs`: `1,775,548 B` (`56%`) Flash, `60,496 B` (`18%`) static `DRAM0` | `280` tracked files `[PASS] 100% CLEAN` (with `.secrets.local`); `12/12` `py_compile` PASS; `redact_dataset --dry-run` `0` hits across `89` files |
| **`RTK_Rover`** | `v0.16.0` (`main -> origin/main`) | `dfffbf6` (Phase 2.3 template sync, `.gitattributes`, `examples/settings.sample.json`, branch rename) | `Rover`: `2,160,166 B` (`68%`) Flash, `77,436 B` (`23%`) static `DRAM0` | `218` tracked files `[PASS] 100% CLEAN` (with `.secrets.local`); `test_rover_core_math.py v1.7.5` `13/13` + C++17 syntax PASS |
| **`Differential_Pressure_Meter`** | `v0.3.2` (`main -> origin/main`) | `eb0d5b6` (Phase 2.3 `src/diag/dpm_diag.{h,cpp}`, `docs/project_retrospective.md`, `examples/`) | `Dpm`: `1,843,522 B` (`58%`) Flash, `58,480 B` (`17%`) static `DRAM0` | `56` tracked files `[PASS] 100% CLEAN`; `test_dpm_math.py v1.0.0` `6/6` + `py_compile` PASS |

* **GitHub `RTK-Rover` Remote Default Branch Cutover Note:** `RTK_Rover` local `master` was renamed to `main` and pushed to `origin/main` (`dfffbf6`); remote `master` remains protected on GitHub until `main` is selected as Default Branch in `https://github.com/rguilmet/RTK-Rover/settings` and `git -C RTK_Rover push origin --delete master` is run.
