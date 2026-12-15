# Plan 1: Field_Instrument_Core v1.4.0 Web Portal v2, Browser Wi-Fi OTA, mDNS & Per-Project Power Upgrades

> [!NOTE]
> **Status:** COMPLETE (`2026-12-14`)  
> **Document Version:** `1.0.0`  
> **Released Targets:**  
> - `Field_Instrument_Core`: `v1.4.0` (commit `009e8ee`)  
> - `Magnetic_Field_Scanner`: `v6.2.0` (Pilot, `COM7` + `http://mfs.local/`, commit `3338ad3`)  
> - `RTK_Rover`: `v0.16.0` (`COM3` + `http://rtk.local/`, `FIC v1.4.0`, `.txt` logs, `axp_charge_ma`, Web Portal v2 + Wi-Fi OTA)  
> - `Differential_Pressure_Meter`: `v0.3.0` (`COM5` + `http://dpm.local/`, `FIC v1.4.0`, `.txt` logs, shared `fic_battery_adc`, Web Portal v2 + Wi-Fi OTA)  
> **Core Specification:** [`../fic_observability_remote_control.md`](../fic_observability_remote_control.md)  
> **Reference Plan Style:** [`../../../RTK_Rover/docs/plans/plan_4_fic_observability_and_remote_control.md`](../../../RTK_Rover/docs/plans/plan_4_fic_observability_and_remote_control.md)

---

## 1. Executive Summary, Hardware Baseline & Architectural Invariants

### 1.1 Architectural Objective
Upgrade the shared `Field_Instrument_Core` (`FIC`) HTTP Web Portal across all three instruments (`Magnetic_Field_Scanner`, `RTK_Rover`, and `Differential_Pressure_Meter`) into an offline-capable single-page application (SPA) featuring checkbox multi-file deletion, storage capacity telemetry, live diagnostics and `FICLOG L1` log viewing, dual-layer validated browser Wi-Fi OTA updates, and `ESPmDNS` (`<host>.local`) LAN discovery. In the same release cycle, standardize per-project battery/charging capabilities (`AXP2101` configurable charge current for PMIC boards and shared eFuse-calibrated `analogReadMilliVolts()` monitoring for `ETA6098` boards), add flashable `.ino.bin` + `.ota.json` artifact export to `ci_compile_all.ps1`, and complete the fleet rollout so `RTK_Rover` and `Differential_Pressure_Meter` absorb `.txt` session/lifecycle logs (`FIC >= v1.3.3`) alongside Web Portal v2 and Wi-Fi OTA in one final USB flash.

### 1.2 Verified Hardware & Partition Baseline
* **Partition Table (`app3M_fat9M_16MB.csv`):** All four targets in `libraries/Field_Instrument_Core/extras/ci_compile_all.ps1` already share `PartitionScheme=app3M_fat9M_16MB` (`ota_0`: `3 MB` at `0x10000`, `ota_1`: `3 MB` at `0x310000`, `otadata`: `8 KB` at `0xe000`, `ffat`: `9.875 MB` at `0x610000`). Dual-slot Wi-Fi OTA via `<Update.h>` requires zero partition-table changes and preserves `FFat`, `NVS`, and `/sdcard` data.
* **Per-Project Charging & Battery Hardware Matrix:**

| Instrument | Board Profile | Charger IC | Charge Current | Firmware Charge Control? | Battery Voltage Sensing |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **`Magnetic_Field_Scanner`** (`MFS`) | Waveshare `3.49` (`ws349v3`) | `ETA6098` (standalone buck) | Fixed `1.2 A` (`R13 = 150K` on `ISET`) | No (hardware resistor) | `IO4` `200K/100K` (`3.0x`) -- currently uncalibrated `(raw_adc / 4095.0f) * 9.3f` in `Magnetic_Field_Scanner.ino:85` |
| **`Differential_Pressure_Meter`** (`DPM`) | Waveshare `2.8B` (`ws28b`) | `ETA6098` (standalone buck) | Fixed `2.0 A` (`R16 = 82K` on `ISET`) | No (hardware resistor) | `IO4` `200K/100K` (`3.0x`) -- calibrated `analogReadMilliVolts()` + 9-sample median + EMA in `dpm_sensors.cpp:274-319` |
| **`RTK_Rover`** (`RTK`) | Waveshare `3.5B` (`ws35b`) | `AXP2101` (`I2C0 0x34`) | Configurable (`100..1000 mA`), currently hardcoded `0x0B = 500 mA` in `fic_axp2101.c:89-90` | **Yes** (`REG 0x62`, Datasheet Sec 6.13.2.61) | `AXP2101` internal coulomb/ADC telemetry + `STATUS1`/`STATUS2` |

* **`AXP2101 REG 0x62` (`ICC_CFG`) Datasheet Encoding (Sec 6.13.2.61):**
  * `25 * N mA` for `N <= 8` (`0x04..0x08` -> `100..200 mA`, `25 mA` steps).
  * `200 + 100 * (N - 8) mA` for `N = 9..21` (`0x09..0x15` -> `300..1500 mA`, `100 mA` steps).
  * Software clamps configurable `charge_current_ma` cleanly to `100..1000 mA` (`0x04..0x10`) and rounds down to the nearest valid step.

### 1.3 Hard Engineering Invariants & Audit Safeguards
1. **`800-Line / 46,080-Byte / Pure 7-Bit ASCII` Core Cap (`extras/unit_tests/run_tests.py`):**
   * `libraries/Field_Instrument_Core/src/net/fic_web_portal.cpp` is already `755` lines. Adding batch delete, file JSON listing, and OTA routes directly to `fic_web_portal.cpp` would violate the `run_tests.py` `<= 800` line gate (`CoreInvariantTests::test_core_files_under_line_and_ascii_caps`).
   * **Design Rule:** All new Web Portal features MUST live in dedicated sibling modules (`src/net/fic_web_portal_files.cpp`, `src/net/fic_web_portal_ota.cpp`, `src/net/fic_ota_tag.h`, `src/power/fic_battery_adc.{h,cpp}`) so every file under `src/` stays `< 700` lines, `< 40 KB`, and pure 7-bit ASCII.
2. **Zero-DRAM0 Static `PROGMEM` SPA + PSRAM JSON Buffers:**
   * Serve `GET /` directly from `PROGMEM` (`server->send_P`) with zero external CDN URLs so SoftAP field use works completely offline.
   * Allocate JSON formatting buffers for `/api/files`, `/api/logs`, and `/api/health` in PSRAM (`MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT`), freeing immediately after `server->send()`.
   * Preserve existing routes (`/download`, `/view`, `/delete`, `/upload`, `/set_time`, `/api/health`, `/api/cmd`) for backward compatibility with `fic_debug_cli.py` and scripts.
3. **Dual-Layer OTA Cross-Flash Guard (`FIC_OTA_TAG`):**
   * **Audit Finding:** Inspection of compiled Arduino-ESP32 `3.3.12` `.ino.bin` headers confirmed `esp_app_desc_t.project_name` is stamped `"arduino-lib-builder"` across all sketches and therefore **cannot** distinguish `MFS`, `RTK_Rover`, and `DPM`.
   * **Design Rule:** Define `FIC_DEFINE_OTA_TAG(app_id, board_id, fw_ver)` in `.rodata` (`0 B` DRAM0):
     `"FIC_APP_TAG:APP=<app>;BOARD=<board>;FW=<ver>\n"`
   * **Client-Side Check (SPA & `fic_ota_push.py`):** Scans the selected `.bin` `ArrayBuffer` locally before upload and blocks mismatched hardware/app images in UI.
   * **Server-Side Streaming Guard (`fic_web_portal_ota.cpp`):** Rejects writes if `is_write_locked_cb` is active (`HTTP 423`), checks `X-FIC-Token` when configured (`HTTP 401`), verifies `0xE9` ESP32 image magic at offset `0` and `0xABCD5432` `esp_app_desc_t` magic at offset `0x20`, pauses SD/FFat log flushes via `fic_web_portal_is_ota_active()`, feeds every uploaded chunk through `FicOtaTagScanner_t` during `Update.write()`, and **aborts (`Update.abort()`, `HTTP 400`)** if the matching `APP=<app>;BOARD=<board>;` tag is absent or mismatched -- never calling `Update.end(true)` without verification. On verified completion, logs `FIC_LOG_EVT`, calls `fic_log_ctrl_flush()` + `fic_device_life_commit_nvs(true)`, replies `200 OK`, and restarts cleanly via a `500 ms` deferred reboot in `fic_web_portal_handle()` so `abn_n` stays `0`.
4. **Active-Session Log & Config Safeguards:**
   * Both `GET /api/files` and batch/single delete endpoints query `fic_log_ctrl_get_stats(&st)` and block deletion of `st.active_file` (`/logs/session_<ts>.txt`) with `HTTP 409` / `protected: true`.
   * `settings.json` (on SD and FFat) is tagged `critical: true` in `/api/files` so Select All / Log/BMP bulk-selection presets leave configuration files untouched by default.
5. **Strict `DRAM0 <= 25%` (`< 80 KB`) Gate Across All 4 Targets:**
   * Adding `ESPmDNS` and `Update.h` must keep static `DRAM0 <= 25%` across `CoreSmoke_35B`, `RTK_Rover` (currently `22%`), `Magnetic_Field_Scanner` (`17%`), and `Differential_Pressure_Meter` (`16%`), with post-setup internal heap `>= 100 KB` on all devices.

### 1.4 Pre-Flight Reading List (Workspace Relative Paths)
1. **Rules:** `AGENTS.md`, `libraries/Field_Instrument_Core/docs/fic_observability_remote_control.md`
2. **Core Web Portal & Diag:** `libraries/Field_Instrument_Core/src/net/{fic_web_portal.h,fic_web_portal.cpp,fic_web_portal_diag.cpp,fic_web_portal_html.h,fic_web_portal_html.cpp}`, `libraries/Field_Instrument_Core/src/diag/{fic_log_ctrl.h,fic_log_sd.cpp,fic_device_life.h}`
3. **Core Power, CI & Tests:** `libraries/Field_Instrument_Core/src/power/{fic_axp2101.h,fic_axp2101.c}`, `libraries/Field_Instrument_Core/extras/{ci_compile_all.ps1,unit_tests/run_tests.py,unit_tests/test_fic_core.cpp}`
4. **Instruments:** `Magnetic_Field_Scanner/{Magnetic_Field_Scanner.ino,user_config.h,src/settings_manager/*}`, `RTK_Rover/{RTK_Rover.ino,user_config.h,src/settings_manager/*}`, `Differential_Pressure_Meter/{Differential_Pressure_Meter.ino,user_config.h,src/dpm_sensors/*}`

---

## 2. Phased Implementation Roadmap

### 2.0 Orchestrator Model & Effort Checkpoint Protocol
* **Starting Tier:** Start **Phase 1.1** on **`Orchestrator Neon (High)`** (`gemini-4-neon` planner + `gemini-4-hydrogen` executor).
* **Phase-Transition Switch Checkpoints:** At each `[MODEL / EFFORT CHECKPOINT]` boundary (before **Phase 1.3**, **Phase 1.4**, and **Phase 1.5**), pause tool execution, print the checkpoint banner in chat, and wait for user confirmation so the UI model/effort selector can be switched cleanly between turns.
* **2-Strike Escalation Rule:** If any build, collision/invariant test, or bench verification gate fails twice during a `Medium` or `claude-sonnet-5-5` phase (or `DRAM0` approaches `> 24%`), halt immediately, print a reverse `[MODEL / EFFORT CHECKPOINT]` recommending `Orchestrator Neon (High)` -- or **`Orchestrator Carbon`** / **`Orchestrator Opus`** if `Orchestrator Neon (High)` stalls twice on a memory, OTA flash, or concurrency fault -- and wait for user confirmation.

---

### Phase 1.1 -- Core File API, Batch Delete, Active-Log Protection, Live Logs & `ESPmDNS` (`Field_Instrument_Core`)
**Model / Effort:** `Orchestrator Neon (High)` (`gemini-4-neon`) | **Escalate (2-strike):** `Orchestrator Carbon` or `Orchestrator Opus`

1. **Extend Portal Configuration (`src/net/fic_web_portal.h` & `src/net/fic_web_portal.cpp`):**
   * Append zero-init-safe fields to `FicWebPortalCfg_t`:
     * `const char *mdns_hostname` (e.g. `"mfs"`, `"rtk"`, `"dpm"`)
     * `const char *app_id` (e.g. `"MFS"`, `"RTK"`, `"DPM"`)
     * `const char *board_id` (e.g. `"ws349v3"`, `"ws35b"`, `"ws28b"`)
     * `bool ota_enabled` (effective when `app_id && board_id` are non-empty, gated by token/lock)
   * Declare `bool fic_web_portal_is_ota_active(void);`.
   * In `fic_web_portal.cpp`:
     * Start `<ESPmDNS.h>` (`MDNS.begin(s_cfg.mdns_hostname)` + `MDNS.addService("http", "tcp", port)`) on STA connect when `mdns_hostname` is non-empty, logging `[WIFI] mDNS: http://<host>.local/`, and call `MDNS.end()` during `fic_web_portal_handle()` teardown (`s_wifi_stop_pending`).
     * Register routes via `fic_web_portal_files_register(s_server, &s_cfg)` and `fic_web_portal_ota_register(s_server, &s_cfg)`.
     * Update `/delete` handling to reuse the active-log protection check so single-row deletes cannot unlink the open `session_*.txt` file.
2. **Add Batch File Management Module (`src/net/fic_web_portal_files.cpp`):**
   * `GET /api/files?fs=sd|ffat`: returns JSON containing storage capacity (`free_bytes`, `total_bytes` via `fic_fs_get_space_bytes()` under `active_fs_mux()`), `active_log`, and sorted file entries (`path`, `name`, `size`, `mtime`, `dt`, `is_bmp`, `protected`, `critical`). Build JSON in PSRAM (`MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT`).
   * `POST /api/files/delete`: accepts `fs` and a newline-separated or JSON array of relative paths (bounded batch size, checking `is_path_safe()` on every path), rejects with `HTTP 423` when `is_write_locked_cb` is true, marks the open `st.active_file` as `skipped` (`protected`), removes remaining targets under `active_fs_mux()` with periodic `vTaskDelay(pdMS_TO_TICKS(1))` yields so Wi-Fi/WDT never starves, and returns JSON `{deleted, skipped, errors}`.
3. **Add Info & Live Log Endpoints (`src/net/fic_web_portal_diag.cpp`):**
   * `GET /api/info`: returns instrument identity (`app`, `board`, `fw`, `fic`, `mdns`, `ip`, `softap`, `ota_ready`, `remote_cmd_armed`, `token_required`, `write_locked`).
   * `GET /api/logs?n=100`: respects `check_remote_token()` (`401` on mismatch when token configured), clamps `n <= 250`, dumps recent `FICLOG L1` records via `fic_log_ctrl_dump_history()` into PSRAM, and returns `text/plain; charset=utf-8`.

---

### Phase 1.2 -- Streaming Wi-Fi OTA (`FIC_OTA_TAG`) & Power/Battery Core APIs (`Field_Instrument_Core`)
**Model / Effort:** `Orchestrator Neon (High)` (`gemini-4-neon`) | **Escalate (2-strike):** `Orchestrator Carbon` or `Orchestrator Opus`

1. **Create Portable OTA Tag & Stream Scanner (`src/net/fic_ota_tag.h`):**
   * Macro `FIC_DEFINE_OTA_TAG(app_id, board_id, fw_ver)` embedding an aligned `.rodata` string:
     `"FIC_APP_TAG:APP=" app_id ";BOARD=" board_id ";FW=" fw_ver "\n"`
   * Pure C/C++ `FicOtaTagScanner_t` incremental stream scanner (`fic_ota_tag_scanner_init`, `fic_ota_tag_scanner_feed`, `fic_ota_tag_scanner_matched`, `fic_ota_tag_scanner_found_tag`) capable of matching `"FIC_APP_TAG:APP=<expected>;BOARD=<expected>;"` across arbitrary TCP/multipart chunk splits and capturing any wrong `"FIC_APP_TAG:..."` found in an uploaded image for explicit error reporting.
2. **Create Streaming Wi-Fi OTA Endpoint (`src/net/fic_web_portal_ota.cpp`) & Logger Pause Hook:**
   * `POST /api/ota` using ESP32 `<Update.h>`:
     * Pre-flight gates: check `s_cfg.ota_enabled && s_cfg.app_id && s_cfg.board_id` (`403` if unconfigured), `check_remote_token` (`401` if token configured and missing/wrong), `is_write_locked_cb` (`423` if actively scanning/logging field data).
     * Upload start (`UPLOAD_FILE_START`): set `s_ota_in_progress = true` (which exposes `fic_web_portal_is_ota_active() == true`), validate minimum header size/first-byte `0xE9` image magic and `0xABCD5432` `esp_app_desc_t` magic at offset `0x20` on the first chunk, initialize `FicOtaTagScanner_t`, and call `Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)`.
     * Upload chunks (`UPLOAD_FILE_WRITE`): feed chunk through `fic_ota_tag_scanner_feed()`, call `Update.write(buf, len)`, yield `vTaskDelay(1)` periodically.
     * Upload completion (`UPLOAD_FILE_END`): require `!Update.hasError() && fic_ota_tag_scanner_matched(&scanner)`. If tag is missing or mismatched, call `Update.abort()` immediately, set `s_ota_in_progress = false`, and return `HTTP 400` naming expected vs. detected `FIC_APP_TAG`.
     * On verified match: call `Update.end(true)`, emit `FIC_LOG_EVT(FIC_CAT_SYS, "ota_ok=1;bytes=%lu", ...)`, call `fic_log_ctrl_flush()` and `fic_device_life_commit_nvs(true)`, return `HTTP 200` JSON `{"ok":true,"reboot_ms":500}`, and schedule a `500 ms` deferred `ESP.restart()` handled in `fic_web_portal_handle()`.
   * Guard `src/diag/fic_log_sd.cpp` to skip SD/FFat log flushes while `fic_web_portal_is_ota_active()` is true so OTA Flash erase cycles never contend with SPI/SD/FFat I/O.
3. **Standardize Per-Project Power & Battery APIs (`src/power/fic_axp2101.{h,c}`, `src/power/fic_battery_adc.{h,cpp}`):**
   * In `fic_axp2101.{h,c}`:
     * Implement `uint8_t fic_axp2101_encode_icc_ma(uint16_t ma, uint16_t *actual_ma_out)` per `AXP2101` Datasheet Section 6.13.2.61 (`REG 0x62`), safely clamping to `[100, 1000] mA` (`0x04..0x10`) and rounding down to nearest datasheet step.
     * Implement `bool fic_axp2101_set_charge_current_ma(uint16_t ma, uint16_t *actual_ma_out)` and `void fic_axp2101_init_cfg(uint16_t charge_current_ma)`. Preserve `void fic_axp2101_init(void)` as `fic_axp2101_init_cfg(500U)`.
   * Create `src/power/fic_battery_adc.{h,cpp}` generalizing the eFuse-calibrated `analogReadMilliVolts()` + 9-sample insertion-sorted median + EMA (`0.85/0.15`) + piecewise-linear Li-ion `pct` lookup + `usb_likely` / `low_warn` / `crit_warn` hysteresis model proven on `DPM`.
   * Export both new headers in `src/Field_Instrument_Core.h`.
4. **Expand Host Unit Tests (`extras/unit_tests/{test_fic_core.cpp,run_tests.py}`):**
   * Add unit tests covering split-chunk `FicOtaTagScanner_t` match/mismatch extraction, `fic_axp2101_encode_icc_ma()` steps and clamps (`0..2000 mA`), and `fic_battery_adc` curve monotonicity + bounds.
   * Run `python extras/unit_tests/run_tests.py` and verify 800-line / 46 KB / pure 7-bit ASCII invariants pass.

> **[MODEL / EFFORT CHECKPOINT]** After Phase 1.2 passes host unit tests, pause and switch UI selector from `Orchestrator Neon (High)` to **`Orchestrator Neon (Medium)`** (or `claude-sonnet-5-5`) before executing Phase 1.3.

---

### Phase 1.3 -- Web Portal v2 PROGMEM SPA UI, Artifact Export & Push Tooling (`Field_Instrument_Core v1.4.0`)
**Model / Effort:** `Orchestrator Neon (Medium)` (or `claude-sonnet-5-5`) | **Escalate (2-strike):** `Orchestrator Neon (High)` -> `Orchestrator Carbon` / `Orchestrator Opus`

1. **Build Compact Zero-CDN PROGMEM SPA (`src/net/fic_web_portal_html.{h,cpp}`):**
   * Replace inline HTML table assembly with a clean `PROGMEM` SPA (`< 700` lines, `< 36 KB`, zero external fonts/CDNs) providing 4 tabs:
     * **Files Tab:** Storage switcher (`SD Card` / `FFat` when available), Free/Total progress bar, Upload form (with client/server lock banner), Quick-Sort controls, per-row checkboxes, **Select All**, **Select Logs**, **Select Images**, and **Delete Selected (N)** button with a single `confirm()` summary calling `POST /api/files/delete`. Open `protected` active session log shows a lock badge with disabled checkbox; `settings.json` shows a `config` badge and stays unchecked under bulk log/image presets. Preserves `[View]` (including `fic_web_render_view_image_page` BMP -> PNG converter) and in-memory Blob `[Download]`.
     * **Diagnostics & Logs Tab:** Live `/api/health` summary cards (`DRAM0` free & largest block, `PSRAM`, `I2C0/I2C1` errors, `boot_n`/`abn_n`, task stack HWMs, uptime/UTC) + recent `/api/logs?n=120` viewer with filter box (`EVT`/`FLT`/`AGG`/`CMD`) and Auto-Refresh toggle.
     * **Firmware OTA Tab:** Shows active `app_id`, `board_id`, current `fw_ver`, and token input (auto-stored in `sessionStorage` if `token_required` is true). Lets user pick a `.ino.bin` file, scans its bytes locally in JS for `FIC_APP_TAG:` to verify target compatibility *before* uploading, shows upload XHR progress bar + reboot countdown, and verifies health after reconnect.
     * **Remote Console Tab:** Interactive CLI command runner over `POST /api/cmd` (`VER`, `STATUS`, `HEALTH`, `I2C SCAN`, `LOGDUMP`, etc.), clearly displaying armed vs. `403` disarmed status and `settings.json` setup hint when disarmed.
2. **Add Binary Export & Tag Verification to `extras/ci_compile_all.ps1`:**
   * Add optional `-ExportDir` parameter (e.g., `-ExportDir build_artifacts`; add `build_artifacts/` to `.gitignore` if needed so tracked repos stay clean).
   * Pass `--output-dir <ExportDir>/<Target>` to `arduino-cli compile` when `-ExportDir` is provided, scan `.ino.bin` for `FIC_APP_TAG:` metadata, and generate `<ExportDir>/<Target>/<Target>.ota.json` with `{app, board, fw, sha256, size_bytes, bin_file}`.
3. **Add `extras/tools/fic_ota_push.py`:**
   * CLI uploader with independent `__filename__` / `__version__` banner (`=== fic_ota_push.py v1.0.0 ===`).
   * Queries `GET <url>/api/info` (or skips with `--force`), verifies local `.ino.bin` `FIC_APP_TAG` matches target `(app, board)` *before* sending bytes, streams `POST <url>/api/ota` with optional `--token`, and polls `GET <url>/api/health` after reboot to confirm updated `fw` and unchanged `abn_n`.
4. **Release `Field_Instrument_Core v1.4.0`:**
   * Bump `library.properties` and `src/Field_Instrument_Core.h` to `1.4.0`.
   * Update `CHANGELOG.md`, `README.md`, and `docs/fic_observability_remote_control.md`.
   * Run Gate `W1` (`run_tests.py`, `check_secrets.py`) and Gate `W2` (`ci_compile_all.ps1 -Target All`).

> **[MODEL / EFFORT CHECKPOINT]** Before Phase 1.4 (`Magnetic_Field_Scanner` pilot hardware/firmware work), switch UI selector back to **`Orchestrator Neon (High)`**.

---

### Phase 1.4 -- Pilot Rollout on `Magnetic_Field_Scanner` (`v6.1.1 -> v6.2.0`, `COM7`)
**Model / Effort:** `Orchestrator Neon (High)` (`gemini-4-neon`) | **Escalate (2-strike):** `Orchestrator Carbon` or `Orchestrator Opus`

1. **Wire OTA Tag, mDNS & Web Portal Config (`Magnetic_Field_Scanner.ino`, `user_config.h`):**
   * Add `FIC_DEFINE_OTA_TAG("MFS", "ws349v3", MFS_FW_SEMVER);`.
   * Set `wcfg.mdns_hostname = "mfs"`, `wcfg.app_id = "MFS"`, `wcfg.board_id = "ws349v3"`, `wcfg.ota_enabled = true`.
2. **Migrate MFS Battery Monitor to `fic_battery_adc` (`Magnetic_Field_Scanner.ino`, `src/settings_manager/*`, `src/ui/*`):**
   * Replace `(raw_adc / 4095.0f) * 9.3f` in `task_battery_monitor` with `fic_battery_adc_sample()` configured for `IO4`, `3.0x` divider (`R3=200K / R15=100K`), `bat_cal_factor` (default `1.0`), and `battery_capacity_mah` (default `3000` for 18650) persisted in `settings.json`.
   * Add sustained low-battery UI warning banner (`<= 3.55 V` when off USB) and critical auto-flush (`<= 3.40 V` sustained `5 s`: `fic_log_ctrl_flush()`, `fic_device_life_commit_nvs(false)`).
3. **Compile, Flash `COM7` & Execute Full Pilot Gates (`W3..W6`):**
   * Bump `MFS_FIRMWARE_VERSION` to `"v6.2.0"` (`MFS_FW_SEMVER = "6.2.0"`).
   * Compile cleanly (`--warnings default`, `DRAM0 <= 25%`), flash via USB `COM7`, verify `mfs.local` & `<device-lan-ip>`, execute Web Portal batch delete (`W3`), negative cross-flash OTA rejection test with `RTK_Rover.ino.bin` + real self-OTA re-flash verifying `abn_n` stays `0` (`W4`), live Diagnostics/Logs/Console tabs (`W5`), and calibrated 18650 battery ADC readout (`W6`).
   * Note on Antigravity proxy: browser/LAN CLI (`fic_ota_push.py` / `curl` / browser) runs from user LAN host if Antigravity terminal sandbox proxy blocks raw `192.168.1.x` HTTP calls; USB `COM7` verifies firmware/NVS/log state directly.
4. **Tiered Docs Sync, Commit & Push (`Magnetic_Field_Scanner v6.2.0`):**
   * Update `CHANGELOG.md`, `README.md`, `docs/project_overview.md`, and `docs/user_manual.md`. Run `check_secrets.py`, commit, and push.

> **[MODEL / EFFORT CHECKPOINT]** Before Phase 1.5, switch UI selector to **`Orchestrator Neon (Medium)`** (or `claude-sonnet-5-5`).

---

### Phase 1.5 -- Fleet Rollout (`RTK_Rover v0.16.0` & `Differential_Pressure_Meter v0.3.0`) + Exported Artifacts
**Model / Effort:** `Orchestrator Neon (Medium)` (or `claude-sonnet-5-5`) | **Escalate (2-strike):** `Orchestrator Neon (High)` -> `Orchestrator Carbon` / `Orchestrator Opus`

1. **Migrate `RTK_Rover` (`v0.15.2 -> v0.16.0`):**
   * Bump `ROVER_FIRMWARE_VERSION` to `"v0.16.0"` (`ROVER_FW_SEMVER = "0.16.0"`).
   * Add `FIC_DEFINE_OTA_TAG("RTK", "ws35b", ROVER_FW_SEMVER);` and wire `wcfg.mdns_hostname = "rtk"`, `wcfg.app_id = "RTK"`, `wcfg.board_id = "ws35b"`, `wcfg.ota_enabled = true`.
   * Add `uint16_t axp_charge_ma` (default `500`, clamped `100..1000 mA`) to `RoverSettings` (`src/settings_manager/settings_manager.{h,cpp}`, `settings.json`) and wire it to `fic_axp2101_init_cfg(settings.axp_charge_ma)` on boot plus `fic_axp2101_set_charge_current_ma()` when settings update.
   * Recompiling against `FIC v1.4.0` automatically upgrades `RTK_Rover` to `.txt` `FICLOG L1` files (`session_<ts>.txt`, `lifecycle.txt`) and Web Portal v2 + Wi-Fi OTA.
2. **Migrate `Differential_Pressure_Meter` (`v0.2.2 -> v0.3.0`):**
   * Bump `DPM_FIRMWARE_VERSION` to `"v0.3.0"` (`DPM_FW_SEMVER = "0.3.0"`).
   * Add `FIC_DEFINE_OTA_TAG("DPM", "ws28b", DPM_FW_SEMVER);` and wire `wcfg.mdns_hostname = "dpm"`, `wcfg.app_id = "DPM"`, `wcfg.board_id = "ws28b"`, `wcfg.ota_enabled = true`.
   * Delegate `dpm_sensors_battery_sample()` ADC sampling helper to `fic_battery_adc` (preserving DPM's RGB backlight + Wi-Fi load model and settings calibration fields).
   * Recompiling against `FIC v1.4.0` automatically upgrades `DPM` to `.txt` `FICLOG L1` files and Web Portal v2 + Wi-Fi OTA.
3. **Final Multi-Repo Compile, Artifact Export & Release Sync:**
   * Run `& .\libraries\Field_Instrument_Core\extras\ci_compile_all.ps1 -Target All -ExportDir build_artifacts` verifying `0` warnings, `DRAM0 <= 25%` (`< 80 KB`) on every target, and valid `FIC_APP_TAG` + `.ota.json` manifests for `MFS`, `RTK_Rover`, and `DPM` (ready for one-time `arduino-cli upload --input-dir` per board with zero recompiling).
   * Sync tiered minor-release documentation (`CHANGELOG.md`, `README.md`, `docs/project_overview.md`, `docs/user_manual.md`, `docs/fic_observability_remote_control.md`), run `python scripts/check_secrets.py` in every repository, and commit/push `Field_Instrument_Core v1.4.0`, `RTK_Rover v0.16.0`, and `Differential_Pressure_Meter v0.3.0`.
   * If `COM3` (`RTK_Rover`) and `COM5` (`DPM`) are connected during Phase 1.5, flash them using the exported `build_artifacts` binaries and run quick post-flash verification; otherwise user flashes each board once via `arduino-cli upload --input-dir` and uses browser Wi-Fi OTA for all future updates.

---

## 3. Verification Gates & Security Checklist

| Gate | Scope | Pass Criteria |
| :--- | :--- | :--- |
| **`W1` Host Unit & Lint Gate** | `Field_Instrument_Core` | `python extras/unit_tests/run_tests.py` passes (including split-chunk `FicOtaTagScanner_t`, `AXP2101` `REG 0x62` encoding, `fic_battery_adc` monotonicity, `< 800` lines, `< 46 KB`, pure 7-bit ASCII). `python scripts/check_secrets.py` reports `[PASS] 100% CLEAN`. |
| **`W2` Cross-Project Compile & Artifact Gate** | All 4 targets | `ci_compile_all.ps1 -Target All -ExportDir build_artifacts` exits `0` with `0` compiler warnings, static `DRAM0 <= 25%`, and valid `FIC_APP_TAG` + `.ota.json` manifests for `CoreSmoke_35B`, `RTK_Rover`, `Magnetic_Field_Scanner`, and `Differential_Pressure_Meter`. |
| **`W3` File Manager & Batch Delete Gate** | `MFS` (`COM7` + LAN) | Portal renders offline (zero external requests); checkboxes + Select All + single-confirm batch delete removes selected files cleanly; attempting to delete active `session_*.txt` returns `409` / `skipped`; `settings.json` stays unchecked on bulk log/image presets; active field lock returns `423`. |
| **`W4` Dual-Layer Wi-Fi OTA Safety Gate** | `MFS` (`COM7` + LAN) | Uploading `RTK_Rover.ino.bin` or corrupt binary is rejected in JS before upload and blocked (`HTTP 400`, `Update.abort()`) by `POST /api/ota` without corrupting flash; uploading valid `MFS v6.2.0` `.ino.bin` flashes cleanly, flushes SD/NVS, reboots in `~5 s` with `abn_n` unchanged and settings/files intact. |
| **`W5` Diagnostics, Live Logs & `mDNS` Gate** | `MFS` (`COM7` + LAN) | `http://mfs.local/` resolves on LAN; Diagnostics tab displays live `/api/health`; Logs tab streams `/api/logs`; Remote Console enforces `403` when `remote_cmd_enabled=false` and `401` on invalid `X-FIC-Token`. |
| **`W6` Power & Battery Telemetry Gate** | `MFS`, `RTK_Rover` | `MFS` `fic_battery_adc` matches multimeter within `+/- 0.05 V` on battery and triggers low-battery warning at `<= 3.55 V`; `RTK_Rover` `axp_charge_ma` updates `AXP2101 REG 0x62` cleanly (`100..1000 mA`). |
| **`S1` Pre-Push Security Gate** | All 4 repos | `python scripts/check_secrets.py` clean (`0` new tokens, zero SSIDs/passwords/tokens/private IPs leaked in git-tracked files). |
