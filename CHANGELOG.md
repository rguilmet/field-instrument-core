# Changelog

## [v1.4.0] - 2026-12-14
### Added
- **Web Portal v2 Offline `PROGMEM` SPA (`src/net/fic_web_portal_html.{h,cpp}`, `src/net/fic_web_portal.cpp`):** Replaced inline table generation with a zero-CDN `PROGMEM` SPA served directly via `send_P()` (`0 B` static `DRAM0`), featuring 4 tabs: Files (SD/FFat switcher, free/total capacity bar, checkbox multi-file delete, Select All / Logs / Images presets excluding `settings.json` and locked active session logs, upload lock banner, Blob downloads, BMP->PNG viewer), Diagnostics & Logs (`/api/health` KPIs + live `FICLOG L1` viewer), Firmware OTA (local `ArrayBuffer` tag pre-check + XHR progress + post-reboot reconnect check), and Remote Console (`POST /api/cmd`).
- **Batch File, Info & Live Log APIs (`src/net/fic_web_portal_files.cpp`, `src/net/fic_web_portal_diag.cpp`, `src/net/fic_web_portal.cpp`):** Added `GET /api/files`, `POST /api/files/delete` (`HTTP 423` write-lock and `protected` active session log safeguards), `GET /api/info`, `GET /api/logs?n=...` (`X-FIC-Token` gated), and `HTTP 409` active-log protection on `/delete`, all using PSRAM JSON/log buffers.
- **Dual-Layer Streaming Wi-Fi OTA & `ESPmDNS` (`src/net/fic_ota_tag.h`, `src/net/fic_web_portal_ota.cpp`, `src/diag/fic_log_sd.cpp`):** Added `FIC_DEFINE_OTA_TAG(app, board, fw)` (`.rodata`-anchored with `0 B` DRAM0), chunk-safe `FicOtaTagScanner_t`, `POST /api/ota` (`0xE9` + `0xABCD5432` header validation, `Update.abort()` on missing/mismatched `FIC_APP_TAG`, `fic_web_portal_is_ota_active()` SD flush pause guard, clean log/NVS flush + `500 ms` deferred reboot), and STA `ESPmDNS` (`http://<host>.local/`).
- **Standardized Per-Project Power & Battery APIs (`src/power/fic_axp2101.{h,c}`, `src/power/fic_battery_adc.{h,cpp}`):** Added `fic_axp2101_encode_icc_ma()`, `fic_axp2101_set_charge_current_ma()`, and `fic_axp2101_init_cfg()` (`100..1000 mA` `REG 0x62` encoding), plus shared eFuse-calibrated `analogReadMilliVolts()` + 9-sample median + `0.85/0.15` EMA + 11-point Li-ion curve + hysteresis helper `fic_battery_adc`.
- **CI Artifact Export & OTA Push Tooling (`extras/ci_compile_all.ps1`, `extras/tools/fic_ota_push.py`, `extras/unit_tests/`):** Added `-ExportDir` (`.ino.bin` + `.ota.json` SHA-256/tag manifests) and `-Jobs` concurrency cap to `ci_compile_all.ps1`, created `fic_ota_push.py` (`v1.0.0`) CLI uploader, and expanded `test_fic_core.cpp` + `run_tests.py` (`v1.3.0`).

## [v1.3.3] - 2026-12-14
### Fixed & Changed
- **Browser-Safe `.txt` Log Extensions (`src/diag/fic_log_sd.cpp`, `docs/fic_observability_remote_control.md`):** Renamed MicroSD diagnostic logs from `session_<ts>.log` and `lifecycle.log` to `session_<ts>.txt` and `lifecycle.txt` so web browsers download and preview logs directly as `text/plain` without security blocks.
- **SD Flush Concurrency & Idle Mutex Churn (`src/diag/fic_log_sd.cpp`):** Serialized `check_sd_space_ok()` cleanly inside `file_mux` + `fic_fs_lock()` inside `fic_log_ctrl_flush()`, and added `s_sd_dirty_unflushed` tracking so idle `loop()` calls no longer churn `file_mux`/`log_mux` every `10 ms` once dirty data is flushed.
- **Console Ring Decoupling (`src/diag/fic_log_ctrl.cpp`):** Buffered serial console output in a `4 KB` PSRAM `s_ser_ring` and drained `512 B` chunks under a separate `s_console_mux` after releasing `log_mux` (`s_console_mux -> log_mux` strict lock order), preventing `HWCDC::write()` backpressure when USB is connected without an open terminal from stalling `log_mux` and dropping boot `EVT`/`MEM` records.
- **Capacitive Touch Glitch & OOB Filtering (`src/display/fic_lvgl_port.c`):** Added raw-coordinate out-of-bounds rejection (`> panel_dim + 32` instead of clamping noise spikes onto screen edges) and a 2-consecutive-poll press confirmation filter (`press_streak >= 2`) in `TouchInputReadCallback()` to suppress single-frame capacitive/I2C phantom touches (while keeping virtual `fic_ui_sim` taps/swipes instant).

## [v1.3.2] - 2026-12-13
### Added
- **VFS-Mount-Aware FAT Free-Space Query (`src/storage/fic_fs_manager.{h,cpp}`):** Added `fic_fs_get_space_bytes(const char *vfs_mount_path, uint64_t *total_bytes_out, uint64_t *free_bytes_out)` backed by `esp_vfs_fat_info()`. Avoids the Arduino-ESP32 `SD_MMC.totalBytes()` / `usedBytes()` defect (hardcoded `f_getfree("0:")`) that misreads internal `FFat`'s partition whenever `FFat` mounts before MicroSD.

## [v1.3.1] - 2026-12-08
### Fixed
- **Zero-Stack PSRAM Scratch Logging & Event-Task Stack Safety (`src/diag/fic_log_format.cpp`, `src/diag/fic_log_ctrl.{h,cpp}`):**
  - Replaced the stacked local `char` buffers across `fic_log_ctrl_emit()`, `fic_log_ctrl_write_raw_line()`, `emit_formatted()`, `esp_log_vprintf_hook()`, and `fic_log_format_l1()` (~2.4 KB of stack per call) with a single PSRAM-allocated `FicLogScratch_t` workspace (`0 B` `DRAM0`, `0 B` caller stack) serialized under `g_fic_log_shared.log_mux` plus a recursive reentrancy guard, along with a single-pass sanitize-and-redact payload writer inside `fic_log_format_l1()`.
  - Added `fic_log_ctrl_vwrite_raw(const char *fmt, va_list args)` and `FIC_LOG_NOINLINE` pre-init/reentrant console fallback helpers so Wi-Fi event callbacks running on ESP-IDF's compact `arduino_events` (`4,096 B`) task stack never trigger a stack canary panic.
- **Web Portal Duplicate-Route Guard (`src/net/fic_web_portal.cpp`):**
  - Guarded `setup_web_routes()` with `static bool s_routes_registered` so repeated portal Start/Stop cycles reuse the existing `WebServer` handler table without appending duplicate handlers in `DRAM0`, and trimmed `web_log()` stack usage to `224 B`.

## [v1.3.0] - 2026-12-08
### Added
- **Generalized Observability, Logging & Remote-Control Platform (`src/diag/`, `src/net/fic_web_portal_diag.cpp`):**
  - `docs/fic_observability_remote_control.md`: Canonical engineering specification for UTC time discipline, `FICLOG L1` 10-field multi-delimiter (`|` -> `;` -> `,`) schema, retention/backpressure policy, three-layer Birth & Life Record, and remote control over Serial / HTTP / reserved `FICP v1.1`.
  - `fic_log_format.{h,cpp}` & `fic_log_ctrl.{h,cpp}`: Two-stage early-boot logging (`BOOT+...` / `utcOff=UNK` in PSRAM -> `BOOT_SYNC` `HDR` anchor -> rotating `2 MB x 20` SD session logs + never-pruned `/logs/lifecycle.log`), `32 KB` non-draining PSRAM history ring (`LOGDUMP`), 6 levels x 16 categories, auto-expiring `ttl_s` debug leases, `FIC_LOG_RL` rate-limiter, `> 75%` priority backpressure, and automatic secret redaction (`***`).
  - `fic_device_life.{h,cpp}`: Read-only factory ESP32 eFuse MAC `device_id`, persistent `NVS` (`"fic_life"`) lifetime counters (`first_boot_utc`, `boot_count`, `abnormal_reset_count`, `fw_update_count`, `cal_count`, `i2c_present_mask`), and zero-Flash `RTC_NOINIT_ATTR` crash breadcrumb safe during live 2.8B RGB scans.
  - `fic_cmd_router.{h,cpp}` & `fic_ui_sim.{h,cpp}` & `fic_stat_agg.h`: Flash-resident command tables (`HELP`, `PING`, `VER`, `HEALTH`, `LIFE`, `STACK`, `I2C`, `LOGCFG`, `LOGDUMP`, `UI LIST/TILE/ACT/TAP/SWIPE`, `SHOT`, `LS`, `REBOOT`), `cid` correlation IDs, virtual touch injection into `fic_lvgl_port.c`, and Welford `FicStatAgg_t` `AGG` summaries.
  - `fic_web_portal_diag.cpp`: Optional `settings.json`-gated `GET /api/health` and `POST /api/cmd` routes (`X-FIC-Token` support) + `fic_web_portal_is_remote_cmd_armed()`.
  - `src/display/fic_ui_widgets.{h,cpp}`: Purely visual `<` / `>` scroll indicators (`fic_ui_attach_scroll_indicators`) for horizontally scrollable LVGL button rows.
  - `src/ble/fic_ble_protocol.h`: Reserved `FICP v1.1` IDs (`FICP_MSG_DIAG_CMD_REQ = 0x40`, `FICP_MSG_DIAG_CMD_RSP = 0x41`, `FICP_FEAT_DIAG_REMOTE`).
  - `extras/tools/fic_debug_cli.py`: Cross-instrument host triage & AI debugging CLI (`--serial` / `--http`) supporting `cmd`, `health`, `life`, `logdump`, `ui-walk`, `triage-bundle`, and `parse-log` (with retroactive `BOOT_SYNC` UTC reconstruction).

## [v1.2.14] - 2026-12-07
### Fixed
- **TWDT Yield During `FFat` BMP Screenshot Writes (`src/display/fic_screenshot.cpp`):**
  - Added a `1 ms` `vTaskDelay(pdMS_TO_TICKS(1))` yield after every chunk write inside `fic_screenshot_save_bmp()`, preventing IDLE-task starvation and TWDT resets during multi-second `921,654 B` internal SPI Flash (`FFat`) writes.
- **Waveshare `ESP32-S3-Touch-LCD-2.8B` `12 MHz` RGB Timing Defaults (`src/boards/waveshare_s3_28b.h`):**
  - Updated `FIC_WS28B_RGB_*` defaults to `HPW=10, HBP=40, HFP=40, VPW=6, VBP=18, VFP=16` at `12.0 MHz` (`PLL240M / 20`, `31.0 Hz`, `24.0 MB/s` peak) for zero-wrap PSRAM/GDMA margin.

## [v1.2.13] - 2026-12-07
### Fixed
- **Waveshare `ESP32-S3-Touch-LCD-2.8B` RGB Timing Defaults (`src/boards/waveshare_s3_28b.h`):**
  - Updated `FIC_WS28B_RGB_*` default timings to Waveshare's Arduino-verified blanking porches (`HPW=10, HBP=70, HFP=60, VPW=10, VBP=20, VFP=20`) paired with `15 MHz` (`PLL240M / 16`, `35.1 Hz`) for zero-underrun bounce-buffer GDMA margin on prebuilt Arduino-ESP32 `3.3.x` builds without `SPIRAM_FETCH_INSTRUCTIONS`.

## [v1.2.12] - 2026-12-06
### Added
- **Waveshare `ESP32-S3-Touch-LCD-2.8B` Board Profile (`src/boards/waveshare_s3_28b.h`):**
  - Added `fic_board_waveshare_s3_28b()` preset and `FIC_WS28B_*` pin/timing constants verified against the official Waveshare Altium schematic and ESP-IDF `54.6 Hz @ 20 MHz` tight RGB porches (`I2C0` `SCL=7 / SDA=15 @ 400 kHz`, `TCA9554` `0x20` with `IMU_INT1`/`IMU_INT2`/`RTC_INT` bits `4..6` properly configured as inputs, shared `GPIO 1/2` `ST7701S` SPI init / 1-bit `SD_MMC`, `GT911` `0x5D` + `TP_INT=16`, `QMI8658C` `0x6B`, `PCF85063` `0x51`, `BAT_ADC=4` 3:1 divider, active buzzer `EXIO8`).
- **RGB Panel Screenshot Hook (`src/display/fic_screenshot.{h,cpp}`):**
  - Added optional backward-compatible `capture_cb` and `rgb565_little_endian` trailing fields to `FicScreenshotCfg_t` (defaulting to `NULL` / `false` for existing QSPI byte-swapped consumers `RTK_Rover` and `Magnetic_Field_Scanner`) and 8-row DMA chunking (`~11.5 KB` transient, falling back to `2`/`1` rows) so native little-endian 16-bit RGB panels reuse the hardened BMP writer directly.
- **CI Compile Matrix (`extras/ci_compile_all.ps1`):** Added `-Target Dpm` (`Differential_Pressure_Meter`).

## [v1.2.11] - 2026-12-04
### Fixed
- **QMI8658C `I2C0` Stall & Shadow-Lock Protocol (`src/sensors/fic_qmi8658.c`):**
  - Implemented `QMI8658C` Datasheet Section 10.1-10.3 synchronous locking (`CTRL7 = 0x83` `syncSmpl`), issued `CTRL_CMD_AHB_CLOCK_GATING (0x12)` via `CAL1_L = 0x01` and `CTRL9` handshake (`STATUSINT.bit7`) on init/recovery, and lowered accel/gyro ODR to `31.25 Hz` (`0x18`/`0x58`, `29.375 Hz` 6-DOF).
  - Updated `fic_qmi8658_read()` to poll `STATUSINT (0x2D)`, wait `20 us` (`>= 12 us` `data_read_delay`), and read `0x35..0x40` under the recursive `I2C0` lock so shadow registers remain locked until `GZ_H` finishes (preventing `err=0x103` `SDA=0` stalls and torn accelerometer bursts).

## [v1.2.10] - 2026-12-04
### Fixed
- **I2C Bus-Reinit Handle Use-After-Free (`src/bus/fic_i2c_*.{h,c}`, `src/display/fic_lvgl_port.c`, `src/power/fic_axp2101.c`, `src/sensors/fic_qmi8658.c`, `src/rtc/fic_pcf85063.cpp`, `src/sensors/fic_mmc5983ma.cpp`):**
  - Added lock-safe `*_ptr_port()` I2C transfer APIs (`fic_i2c_write_buff_ptr_port()`, `fic_i2c_read_buff_ptr_port()`, `fic_i2c_write_read_dev_ptr_port()`, `fic_i2c_read_buff_stop_start_ptr_port()`) that acquire `fic_i2c_lock_port()` *before* dereferencing the managed `i2c_master_dev_handle_t` global, eliminating the Priority-3 (`fic_lvgl_port_task` Touch) vs. Priority-2 (`RoverUI` PMIC `err=0x103` -> Tier-2 `fic_i2c_reinit_bus()`) `xQueueSemaphoreTake(NULL)` crash when a bus teardown runs between handle copy and mutex acquisition.
  - Added `reinit_gen` generation guards to all legacy by-value `fic_i2c_*_port()` wrappers and ensured fallback `i2c_master_bus_reset()` paths in `fic_i2c_reinit_bus()` and `fic_i2c_reinit_bus1()` always re-attach standard device handles.
- **Wi-Fi Portal Download Hardening (`src/net/fic_web_portal.cpp`):**
  - Replaced `WebServer::streamFile()` in `handleDownload()` (which emitted duplicate `Content-Length` and `Connection: close` headers and ran unthrottled without `fs_mux` or client-disconnect checks) with `fs_mux`-guarded `2048 B` chunked streaming, clean single headers, client disconnect abort handling, and periodic `1 ms` RTOS yields every `16 KB`.

## [v1.2.9] - 2026-12-04
### Changed
- **Balanced 9-DOF Madgwick `beta` (`src/fusion/fic_ahrs_9dof.cpp`):** Adjusted `ahrs_9dof_default_config()` `beta` from `0.15f` to `0.10f` while keeping `accel_gate_g = 0.22f` and `gyro_gate_dps = 90.0f`, cutting stationary MEMS `P/R` noise ~35% while maintaining `2x` faster tilt convergence than `0.05f`.

## [v1.2.8] - 2026-12-04
### Fixed
- **9-DOF Madgwick Gravity-Gating & Convergence Tuning (`src/fusion/fic_ahrs_9dof.cpp`):** Increased `ahrs_9dof_default_config()` `beta` from `0.05f` to `0.15f` (`3x` faster tilt recovery), `accel_gate_g` from `0.12f` to `0.22f` (absorbs `BMI323` `~1.05g` resting norm plus normal footstep dynamics), and `gyro_gate_dps` from `12.0f` to `90.0f` so normal walking turns and tilts do not disable gravity fusion and cause `P/R` integration drift.

## [v1.2.7] - 2026-12-04
### Fixed & Changed
- **Uniform `400 kHz` `I2C0` Speed & Single-Transaction `QMI8658` Reads (`src/bus/fic_i2c_bsp.c`, `src/sensors/fic_qmi8658.c`):**
  - Reverted per-device `100 kHz` mixed-speed clock switching on `fic_imu_dev` (`0x6B`) so all `I2C0` devices share a uniform `400 kHz` clock without ESP32-S3 master clock-divider transitions (`fic_i2c_read_buff_stop_start*()` remains available in `fic_i2c_bsp.h` / `fic_i2c_rw.c`).
  - Switched `fic_qmi8658_init()` and `fic_qmi8658_read()` back to single-transaction `fic_i2c_read_buff()` at uniform `400 kHz` while retaining `62.5 Hz` ODR (`CTRL2 = 0x17`, `CTRL3 = 0x57`).

## [v1.2.6] - 2026-12-04
### Fixed & Improved
- **QMI8658 `I2C0` `100 kHz` + `STOP+START` Read Hardening (`src/bus/fic_i2c_bsp.{h,c}`, `src/bus/fic_i2c_rw.c`, `src/sensors/fic_qmi8658.c`):**
  - Added `fic_i2c_read_buff_stop_start_port()` / `fic_i2c_read_buff_stop_start()` (clean `STOP` between register pointer write and read burst) and switched `fic_qmi8658_init()` / `fic_qmi8658_read()` away from Repeated-START to eliminate `err=0x103` (`ESP_ERR_INVALID_STATE`) stalls on shared `I2C0`.
  - Capped per-device `fic_imu_dev` (`0x6B`) clock to `100 kHz` inside `fic_i2c0_bringup_locked()` (leaving `AXS15231B` Touch and `ES8311` at `400 kHz`), lowered `QMI8658` ODR from `250 Hz` (`0x15`/`0x55`) to `62.5 Hz` (`0x17`/`0x57`), and updated `fic_i2c_recover_port_locked()` to run `i2c_master_bus_reset()` before detaching GPIOs for Tier-1 bit-bang bus clear.
- **Unified 3-Tier Magnetometer Ellipsoid / Sphere Calibration Solver (`src/math/fic_matrix_math.h`, `extras/unit_tests/test_fic_core.cpp`):**
  - Lowered Tier-2 4-parameter 3D sphere threshold in `fit_ellipsoid_3d_f32()` from `sz >= 10.0 uT` to `sz >= 4.0 uT` (with `< 250 uT` center bound on `fit_z = true`), enabling accurate 3D hard-iron `Center.Z` solving on `+/-25-30 deg` tilted survey poles while preserving Tier-1 9-parameter 3D ellipsoid fitting (`sz >= 10.0 uT`) for full figure-8 sphere sweeps and Tier-3 2D-XY fallback for flat spins.
  - Added deterministic pole-tilt 3D sphere (`+/-28 deg` cones, Maine `68 deg` dip) and flat-spin 2D-XY regression tests to `test_fic_core.cpp`.

## [v1.2.5] - 2026-11-28
### Fixed
- **`fic_ring_logger_init()` `fs::File` Vtable Crash (`src/storage/fic_ring_logger.cpp`):** Replaced `memset(logger, 0, sizeof(*logger))` (which wiped the embedded C++ `fs::File` vtable pointer to `NULL` before `logger->file.print()`, causing an immediate ESP32-S3 crash/reboot on the first `REC ON` press) with field-by-field initialization preserving the valid `File` vtable.

## [v1.2.4] - 2026-11-28
### Fixed
- **NimBLE Peripheral Connection State Tracking, DLE & `MSYS_1`-Aligned `CTRL_TX` Pacing (`src/ble/fic_ble_companion.cpp`, `src/ble/fic_ble_dispatch.cpp`):** Added idempotent `on_peer_connected()` invoked on `BLE_GAP_EVENT_CONNECT`, `BLE_GAP_EVENT_LINK_ESTAB` (ESP-IDF v5.x NimBLE w/ `CONFIG_BT_NIMBLE_ENABLE_CONN_REATTEMPT=1`), `BLE_GAP_EVENT_MTU`, and `BLE_GAP_EVENT_SUBSCRIBE`, fixing a condition where `s_state.session.connected` stayed `0` despite MTU negotiation and `CTRL_TX` subscription. Added `ble_gap_update_params()` (`15-30 ms` interval request), `ble_gap_set_data_len(251, 2120)` DLE negotiation, `BLE_GAP_EVENT_CONN_UPDATE` interval tracking, `204 B` `256 B MSYS_1`-aligned `CTRL_TX` chunking with `max(45 ms, conn_itvl_ms + 10 ms)` pacing, and `400 ms` `tx_mux` wait timeout so multi-chunk responses (`0x02 CAPS`, `0x11 SNAPSHOT_RSP`) never drop chunks or exhaust `MSYS_1` mbufs. Updated `caps["core_ver"]` to `"1.2.4"`.

## [v1.2.3] - 2026-11-25
### Changed
- **BLE Primary Advertisement Name & GAP Appearance (`src/ble/fic_ble_companion.{h,cpp}`):**
  - Added optional `gap_appearance` (`0x0540` Generic Sensor default) to `FicBleCompanionCfg_t` and set GAP Appearance via `ble_svc_gap_device_appearance_set()` on BLE sync.
  - Placed Complete Local Name + GAP Appearance + Flags directly in primary `ADV_IND` (`<= 31 B`, clamping name to `22` bytes) and moved the 128-bit FICP service UUID + TX Power into `SCAN_RSP` (`21 B`) so passive BLE scanners see device identity immediately alongside active UUID scanners.

## [v1.2.2] - 2026-11-25
### Added & Hardened
- **BLE Auto-Resume Policy Control & Portal Busy State (`src/net/fic_web_portal.{h,cpp}`):**
  - Added `fic_web_portal_set_ble_auto_resume(bool enabled)` so consolidated instrument radio state machines (e.g., `BLE -> WIFI -> OFF -> BLE`) can suppress automatic BLE restart when stopping Wi-Fi directly into `COMMS: OFF`.
  - Refactored `wifi_connect` task lifecycle into `wifi_connect_worker()` / `wifi_connect_task_entry()` with explicit `s_wifi_task_running` tracking and added `fic_web_portal_is_busy()` so callers never race concurrent `wifi_connect` task teardown when restarting BLE after `WIFI -> OFF`.

## [v1.2.1] - 2026-11-25
### Changed & Hardened
- **`F-11` Web Portal Credential & Write-Lock Hardening (`src/net/fic_web_portal.{h,cpp}`):**
  - Added `get_ap_creds_cb` and `is_write_locked_cb` callbacks to `FicWebPortalCfg_t`.
  - Removed the hardcoded `"12345678"` SoftAP fallback password cleanly; enforces WPA2 `>= 8` char minimum when an AP password is set (or open/null when explicitly empty) and aborts SoftAP cleanly if invalid.
  - Added path-traversal checks (`..`, `\`) across download/upload/delete handlers and returns HTTP `423` when `is_write_locked_cb()` rejects destructive uploads or deletes during active instrument field operations.

## [v1.2.0] - 2026-11-25
### Added
- **Generic FICP (`v1.0.0`) BLE 5.0 Companion Engine (`src/ble/`):**
  - `src/ble/fic_ble_protocol.{h,cpp}`: Hardware-agnostic `0xAA 0x55` frame encoder/parser, `CRC-16/CCITT-FALSE`, streaming `CRC-32`, monotonic `state_rev` & `ControlMode` (`standalone` / `companion_mirror` / `slave_dimmed`) session engine with `5 s` heartbeat watchdog (`3..15 s` bounds), and civil UTC calendar converter.
  - `src/ble/fic_ble_enable.h`: Opt-in BLE controller memory retention header (`<esp32-hal-alloc-ble-mem.h>`) so non-BLE sketches retain full internal `DRAM0` (~36 KB freed).
  - `src/ble/fic_ble_companion.{h,cpp}`, `src/ble/fic_ble_dispatch.cpp`, `src/ble/fic_ble_files.cpp`: Direct ESP-IDF NimBLE C GATT server exposing FIC Primary Service `5f494350-0001-4b10-a8e1-464943500001` (`CTRL_RX`/`CTRL_TX` + optional `STREAM_RX`/`STREAM_TX`, `MTU 517`), Octal PSRAM ring/staging buffers, Core 0 `CTRL_RX`/`STREAM_RX` callbacks, Core 1 `loop()` dispatch, Core messages `0x01..0x34` (`HELLO`/`CAPS`, `HEARTBEAT`, `HEALTH`, `RTC_SET`, `SCREENSHOT_REQ`, `SNAPSHOT`, `CONFIG_UPDATE`, `STATE_EVENT`, `CONTROL_MODE_SET`/`EVENT`, atomic chunked file transfer), and `0x80..0xFF` extension RPC hooks.
- **Core-Enforced BLE <-> Wi-Fi Portal Mutual Exclusion (`src/net/fic_web_portal.{h,cpp}`):**
  - Added `fic_web_portal_register_ble_hooks()` so `fic_web_portal_start()` suspends active NimBLE before `WiFi.mode()` (reclaiming internal `DRAM0`) and automatically resumes BLE when the portal stops or cancels, with zero NimBLE linkage overhead for non-BLE sketches.
- **Verification (`extras/unit_tests/` & `examples/CoreSmoke_35B/`):**
  - Added FICP CRC-16, CRC-32, codec, UUID LE, and watchdog tests to `test_fic_core.cpp` and `run_tests.py` (`v1.1.0`), plus opt-in BLE smoke wiring in `CoreSmoke_35B.ino`.

## [v1.1.1] - 2026-11-24
### Added
- `src/boards/fic_board_types.h` & `README.md`: Exported canonical dual-core FreeRTOS task constants (`FIC_CORE_ACQ = 0`, `FIC_CORE_UI = 1`, `FIC_PRIO_AUDIO = 4`, `FIC_PRIO_LVGL = 3`, `FIC_PRIO_UI_FEED = 2`, `FIC_PRIO_BACKGROUND = 1`) and documented the shared memory/RTOS contract across instruments.

### Changed
- `src/display/fic_lvgl_port.c`: Updated `fic_lvgl_cfg_from_board()` to pick the largest divisor `dma_rows <= 64` of `v_res` keeping `h_res * dma_rows * 2 <= 16384 B` (`24` rows / `20` strips on `320x480`, `40` rows / `16` strips on `172x640`), reducing QSPI flush overhead on narrow panels while keeping internal DMA usage `<= 16 KB`; anchored `fic_lvgl_port_task` to `FIC_PRIO_LVGL` (`3`) on `FIC_CORE_UI` (`1`).

## [v1.1.0] - 2026-11-24
### Added
- `src/boards/fic_board_types.h` & `src/boards/waveshare_s3_349_v3.h`: Added I2C1 `addr_touch`, `exio_sys_en_mask`, `lcd_rst_low_ms`, `touch_swap_xy`, `touch_invert_y`, and `touch_ignore_event_flag` board descriptors for full Waveshare ESP32-S3-Touch-LCD-3.49 v3 support (`200 kHz` I2C0/I2C1, `EXIO6` battery latch, `250 ms` LCD reset, swapped/Y-inverted `172x640` touch).
- `src/bus/fic_i2c_bus1.c`: Attach and reattach `fic_touch_dev` automatically when `cfg->addr_touch != 0`.

### Fixed
- `src/bus/fic_i2c_bsp.c`: Guarded `fic_touch_dev` removal in `fic_i2c_reinit_bus()` on `g_fic_i2c0_cfg.addr_touch != 0` so I2C0 recovery never detaches an I2C1-hosted touch controller.
- `src/display/fic_lvgl_port.{h,c}`:
  - Computed `dma_buf_bytes` rows in `fic_lvgl_cfg_from_board()` as the largest divisor of `v_res` `<= 24` (`20` rows for `640`, `24` rows for `480`) so flush strips cover `100%` of the panel height.
  - Sequenced `exio_sys_en_mask` HIGH immediately and kept `exio_bl_en_mask` LOW during LCD reset/init until `esp_lcd_panel_init()` finishes.
  - Added `fic_touch_dev` fallback across both I2C ports and board-driven X/Y swap, Y-invert, and event-flag relaxation in `TouchInputReadCallback()`.

## [v1.0.1] - 2026-11-24
### Fixed
- `src/boards/waveshare_s3_35b.h`: Set `i2c0.speed_hz` to `400000U` matching Waveshare `01_factory` and added `EXIO2` (`TP_INT`) to `exio_input_mask`; fixed `exio_cam_pwdn_mask` to `(1UL << 0)` (`EXIO0`) so `EXIO7` (`PA_CTRL`) is not treated as camera power-down.
- `src/display/fic_lvgl_port.{h,c}`: Added `fic_lvgl_set_io_expander()` so applications initializing TCA9554 prior to display setup (e.g. MicroSD `EXIO3` probing) can hand off their existing expander handle instead of attaching a second I2C device instance at `0x20`.

## [v1.0.0] - 2026-11-24
### Added
- Completed **Phase 1.2C** (`Field_Instrument_Core v1.0.0` baseline):
  - Added `src/storage/`:
    - `fic_ring_buf.h`: Byte ring buffer primitive (pure C/C++, host-testable).
    - `fic_fs_manager.{h,cpp}`: Primary/fallback `fs::FS` registry and `fs_mux` lock helpers.
    - `fic_ring_logger.{h,cpp}`: Multi-instance PSRAM file ring logger with decoupled `buf_mux` / `file_mux` / `fs_mux` and directory/root fallback.
    - `fic_core_log.{h,cpp}`: `32 KB` PSRAM console + file logger with task-scoped `s_io_owner_task` re-entrancy protection and zero `#define Serial` hijack.
    - `fic_settings_json.{h,cpp}` (`F-12`): Atomic JSON persistence (`.tmp` write + read-back length verify + `.bak` + `rename()`) and multi-tier recovery loader.
  - Added `src/net/`:
    - `fic_web_portal.h`, `fic_web_portal_html.{h,cpp}`, `fic_web_portal.cpp`: Parameterized Core 1 Priority-3 Wi-Fi STA/SoftAP file server, NTP RTC sync, sortable file browser, Blob downloads, and BMP->PNG viewer.
  - Added `extras/unit_tests/` (`test_fic_core.cpp`, `run_tests.py`) and `extras/ci_compile_all.ps1`.
  - Updated `Field_Instrument_Core.h`, `library.properties`, and `examples/CoreSmoke_35B/CoreSmoke_35B.ino` to `1.0.0`.

## [v0.2.0] - 2026-11-24
### Added
- Added port-parameterized `fic_i2c_write_read_dev_port()` in `src/bus/` for I2C0/I2C1 touch portability.
- Added `src/display/` (`fic_axs15231b.{h,c}`, `fic_lvgl_port.{h,c}`, `fic_screenshot.{h,cpp}`).
- Added `src/audio/` (`esp_codec_dev/`, `codec_board/`, `fic_audio_beeper.{h,cpp}`).

## [v0.1.0] - 2026-11-24
### Added
- Initialized `Field_Instrument_Core` Arduino library (`MIT` license, Apache-2.0 preserved on vendored `src/io/`).
- Added board profiles (`boards/`), parameterized dual-bus I2C (`bus/`), TCA9554 IO expander (`io/`), math/fusion (`fic_matrix_math.h`, `fic_ahrs_9dof.{h,cpp}`), sensors (`fic_qmi8658`, `fic_sen0696`, `fic_mmc5983ma`), RTC (`fic_pcf85063`), PMIC (`fic_axp2101`), and `scripts/check_secrets.py`.
