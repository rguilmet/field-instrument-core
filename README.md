# Field_Instrument_Core

Shared ESP32-S3 BSP, resilient dual-bus I2C recovery, display, audio, storage, web portal, sensor drivers, and 9-DOF AHRS math core for Waveshare ESP32-S3 field instruments.

## Included Modules (v1.4.0)
- `boards/`: Declarative board pin/bus descriptors (`FicBoardProfile_t`) with presets for Waveshare ESP32-S3-Touch-LCD-3.5B (`waveshare_s3_35b.h`), Waveshare ESP32-S3-Touch-LCD-3.49 v3 (`waveshare_s3_349_v3.h`), and Waveshare ESP32-S3-Touch-LCD-2.8B (`waveshare_s3_28b.h`).
- `bus/`: Parameterized ESP-IDF `i2c_master` BSP (`fic_i2c_bsp.h`) with FreeRTOS recursive locks, 18-clock open-drain GPIO bus clear, `0x61`/`0x71` sentinel detection, two-tier runtime bus recovery, and bus lifecycle hooks across `I2C_NUM_0` and `I2C_NUM_1`.
- `io/`: `esp_io_expander` + `esp_io_expander_tca9554` wired to `fic_i2c_bsp` bus locks and reattach hooks.
- `display/`:
  - `fic_axs15231b.h`: AXS15231B QSPI LCD vendor driver.
  - `fic_lvgl_port.h`: Board-parameterized LVGL port with `heap_caps_malloc_extmem_enable(64)` -> `4096` UI allocation isolation, lock-free framebuffer capture handshake, sentinel touch filtering, virtual touch injection hook, and `250 ms` touch fault backoff.
  - `fic_ui_widgets.h`: Purely visual `<` / `>` edge scroll indicators (`fic_ui_attach_scroll_indicators`) for horizontally scrollable LVGL containers.
  - `fic_screenshot.h`: Lock-free 24-bit BMP writer using a `2`-row internal DMA chunk buffer (`0 B` static `DRAM0`), primary -> fallback FS failover, and post-close byte-size verification.
- `audio/`:
  - `esp_codec_dev/` & `codec_board/`: Shared ES8311/ES7210 codec framework wired to `fic_i2c_bsp` locks and hooks.
  - `fic_audio_beeper.h`: Priority-4 Core 1 tone synthesizer & queue with dynamic internal DMA PCM buffer.
- `storage/`:
  - `fic_ring_buf.h`: Lock-free-friendly byte ring primitive (`drop_oldest` / `drop_newest` modes).
  - `fic_fs_manager.h`: Primary/fallback `fs::FS` registry, `fs_mux` helpers, and `fic_fs_get_space_bytes()` (`esp_vfs_fat_info()` wrapper).
  - `fic_ring_logger.h`: Multi-instance PSRAM file ring logger with decoupled `buf_mux` / `file_mux` / `fs_mux`.
  - `fic_core_log.h`: Hardened `32 KB` PSRAM console + SD logger with task-scoped re-entrancy (`s_io_owner_task`) and zero `#define Serial` hijack.
  - `fic_settings_json.h`: Atomic JSON persistence (`.tmp` + read-back verify + `.bak` + `rename()`) and recovery loader.
- `diag/`: Generalized observability, logging & remote-control engine:
  - `fic_log_format.h` / `fic_log_ctrl.h`: 10-field `FICLOG L1` (`|` -> `;` -> `,`) UTC formatter, two-stage early-boot `BOOT+...` -> `BOOT_SYNC` anchor, category/level/TTL filtering, `FIC_LOG_RL` rate-limiter, `32 KB` PSRAM history ring (`LOGDUMP`), permanent `/logs/lifecycle.txt`, `2 MB x 20` SD rotation + `< 64 MB` guard, `> 75%` priority backpressure, and automatic secret redaction.
  - `fic_device_life.h`: Three-layer Birth & Life Record (read-only factory eFuse MAC `device_id`, wear-leveled `NVS`, RGB-safe `RTC_NOINIT_ATTR` crash breadcrumb).
  - `fic_cmd_router.h` / `fic_ui_sim.h` / `fic_stat_agg.h`: Flash-resident command dispatcher, online `Welford` KPI aggregator, logical UI actions, and virtual touch/swipe injection over Serial & `settings.json`-gated HTTP (`/api/health`, `/api/cmd`).
- `ble/`:
  - `fic_ble_protocol.h`: Pure C/C++ `FICP v1.0.0` wire frame codec (`0xAA 0x55`, `CRC-16/CCITT-FALSE`), streaming `CRC-32`, `state_rev` & `5 s` slave-mode watchdog.
  - `fic_ble_companion.h` & `fic_ble_enable.h`: Direct ESP-IDF NimBLE C GATT server (`5f494350-0001-4b10-a8e1-464943500001`, `MTU 517`, `CTRL` + optional `STREAM` pipes, Octal PSRAM ring/staging buffers, bidirectional state sync, and atomic SD/FFat file transfer). Include `<ble/fic_ble_enable.h>` once in BLE-enabled sketches.
- `net/`:
  - `fic_web_portal.h`: Core 1 Priority-3 Wi-Fi STA/SoftAP portal with `ESPmDNS` (`http://<host>.local/`), zero-CDN `PROGMEM` SPA (`fic_web_portal_html.h`), PSRAM-backed batch file management (`/api/files`, `/api/files/delete`), live diagnostics (`/api/info`, `/api/health`, `/api/logs`, `/api/cmd`), active session log protection, Blob downloads, BMP->PNG viewer, and automatic BLE companion mutual-exclusion suspend/resume hooks.
  - `fic_ota_tag.h`: `.rodata`-anchored `FIC_DEFINE_OTA_TAG(app, board, fw)` macro and chunk-safe `FicOtaTagScanner_t` driving dual-layer cross-flash-protected streaming Wi-Fi OTA (`POST /api/ota`).
- `math/`: `fic_matrix_math.h` (NxN partial-pivot linear solver, 3x3 inverse/Jacobi eigensolver, 3D ellipsoid & Kabsch alignment).
- `fusion/`: `fic_ahrs_9dof.h` (instance-safe 9-DOF Madgwick filter, 8 right-handed orientation permutations, stationary gyro FOC, gated gravity fusion).
- `sensors/`: `fic_qmi8658.h`, `fic_sen0696.h`, `fic_mmc5983ma.h`.
- `rtc/` & `power/`: `fic_pcf85063.h`, `fic_axp2101.h` (configurable `100..1000 mA` `REG 0x62` charge current), `fic_battery_adc.h` (eFuse-calibrated 9-sample median + EMA + hysteresis monitor).

## Standard FreeRTOS & Memory Contract
All consumer instruments built on `Field_Instrument_Core` share a single ESP32-S3 dual-core and memory architecture (`fic_board_types.h`):
- **Core `0` (`FIC_CORE_ACQ`):** Wireless/TCP-IP stacks and real-time sensor/radio acquisition (`FIC_PRIO_UI_FEED = 2`).
- **Core `1` (`FIC_CORE_UI`):** Real-time I2S audio synthesis (`FIC_PRIO_AUDIO = 4`) above `LVGL` rendering (`FIC_PRIO_LVGL = 3`), UI state/power tasks (`FIC_PRIO_UI_FEED = 2`), and background `loop()` Flash/SD writes, debounced settings saves, and HTTP polling (`FIC_PRIO_BACKGROUND = 1`).
- **Heap & Flash Discipline:** Bulk LVGL UI trees route allocations `>= 64 B` to Octal PSRAM (`heap_caps_malloc_extmem_enable`), keeping `>= 150 KB` internal `DRAM0` free for Wi-Fi/BLE/DMA (`<= 25%` static `.bss`); Flash/SD settings writes must never run inside LVGL or UI tasks.

## Documentation & Specifications
- [`docs/fic_observability_remote_control.md`](docs/fic_observability_remote_control.md): **Observability, FICLOG L1 & Remote Control Specification (`v1.0`)** -- 10-field multi-delimiter log format, UTC canonical time, three-layer NVS/`RTC_NOINIT` life record, retention/backpressure rules, Serial/HTTP/FICP command contracts, and `fic_debug_cli.py` workflow.
- [`docs/fic_companion_protocol.md`](docs/fic_companion_protocol.md): **Field Instrument Companion Protocol (FICP v1.0.0)** -- Generic BLE 5.0 GATT specification (`CTRL` + `STREAM`), `0xAA 0x55` framing, bidirectional settings/state sync, Master-Slave control handoff, chunked file transfer, and Core/Android SDK contracts.
- [`docs/e220-reference.md`](docs/e220-reference.md): **Ebyte E220-900T30S Practical Engineering Reference (`v3.2`)** -- Empirical register map, Mode 0/3 transitions, `AUX` two-regime pacing, Mode 0 RSSI replies, and `CRC24Q` gatekeeper specifications.
- **Hardware Datasheets & Technical Articles:** Archived centrally in [`Field_Instrument_Reference`](https://github.com/rguilmet/field-instrument-reference) (`datasheets/` and `articles/` for ESP32-S3, Waveshare boards, E220, UM982, RM3100, SEN0696, MMC5983MA, QMI8658, ES8311, AXP2101, I2C app notes).

## Verification & Extras
- `extras/tools/`: Reusable hardware bring-up and characterization utilities ([`e220/`](extras/tools/e220) setup, channel scanner, link tester, multi-rate bench suite; [`um98x/`](extras/tools/um98x) Unicore receiver provisioning; [`fic_debug_cli.py`](extras/tools/fic_debug_cli.py); [`fic_ota_push.py`](extras/tools/fic_ota_push.py); [`setup_esp32_ccache.ps1`](extras/tools/setup_esp32_ccache.ps1) `v1.0.0` non-destructive ESP32 `platform.local.txt` `ccache` setup).
- `extras/unit_tests/`: Host C++17 unit tests & ESP32-S3 syntax gate (`python extras/unit_tests/run_tests.py`).
- `extras/ci_compile_all.ps1` (`v2.0.0`): Multi-instrument CI script (`-Target All|Core|Rover|Mfs|Dpm`, persistent `--build-path C:\ArduinoBuildCache\sketches\<Label>`, Git path-filtered smart compile skipping with `-Force`/`-Clean`/`-BaseRef`, `-Jobs 2` default, optional `-ExportDir` `.ota.json` manifests, always-on `check_secrets.py` + `run_tests.py` + `py_compile`, and `ccache`/timing telemetry) enforcing `0` warnings and static `DRAM0 <= 25%`. Two-stage dev funnel: run `run_tests.py` + `-Target Core` during inner-loop edits, reserving `-Target All -Force` for release sign-off.
- `extras/workspaces/RTK-System.code-workspace`: Portable Multi-Root workspace manifest linking `RTK_Rover`, `Field_Instrument_Core`, `RTK-Rover-Mobile`, and `Field_Instrument_Reference`.
- `scripts/check_secrets.py` (`v2.0.0`): Canonical pre-push secrets & privacy scanner covering Cloud/Firebase/Cloudflare/Azure/AWS, Linux SBC/IoT edge (`.env*`, `/etc/default/*`, SSH keys, MQTT/NTRIP/Bearer, RFC1918/Tailscale IPs), and local `.secrets.local` rules (`scripts/install_git_hooks.py v1.2.0`).

## Dependencies
- ESP32 Arduino Core (`esp32:esp32`, ESP-IDF v5 `driver/i2c_master.h`)
- `SensorLib` (`RtcDrv.hpp` / `SensorPCF85063`)
- `lvgl` (`v9.x`)
- `ArduinoJson` (`v7.x`)

## Licensing & Attribution

* **Firmware Core & Tooling (`src/`, `extras/`, `scripts/`):** Licensed under the [MIT License](LICENSE). Upstream Espressif `src/io/`, `src/display/fic_axs15231b.*`, and `src/audio/esp_codec_dev/` files retain `Apache-2.0`; `src/audio/codec_board/` retains `ESPRESSIF MIT`.
* **Authored Documentation (`docs/`):** Licensed under [Creative Commons Attribution 4.0 International (CC-BY-4.0)](https://creativecommons.org/licenses/by/4.0/).
* **Author Attribution:** Roland Guilmet (`rguilmet`) -- see [`CITATION.cff`](CITATION.cff).
