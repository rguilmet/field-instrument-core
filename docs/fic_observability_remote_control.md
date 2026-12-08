# Field Instrument Core: Observability, Logging & Remote Control Specification (FICLOG L1)

**Version:** `v1.0` (`Field_Instrument_Core >= v1.3.0`)
**Scope:** Shared ESP32-S3 field instruments (`RTK_Rover`, `Magnetic_Field_Scanner`, `Differential_Pressure_Meter`)

---

## 1. Architectural Purpose & Three-Class Data Model

All consumer instruments share one lightweight, transport-agnostic observability and remote-control engine designed for `<= 1.4 KB` static `DRAM0`, zero display-blocking Flash/NVS stalls, and instant host/AI log playback:

| Data Class | Record Types | Retention & Storage Behavior | Examples |
| :--- | :--- | :--- | :--- |
| **Structured Logs** | `HDR`, `LIFE`, `FLT`, `EVT`, `CMD`, `DBG`, `RAW` | `32 KB` PSRAM history ring (`LOGDUMP`) + rotating SD session logs (`2 MB x 20`) + permanent `/logs/lifecycle.log` for `LIFE` & severe `FLT`. | Boot sync, FW upgrades, fault/recovery events, remote commands |
| **Aggregated KPIs** | `AGG` | Online `FicStatAgg_t` summaries (`min`, `max`, `mean`, `stddev`, `count`) emitted periodically (e.g. every `60 s`). | Pressure window stats, DRAM0 min/free, I2C error deltas |
| **Transient Live Streams** | N/A (UI / CSV / Stream) | Never dumped raw at `>= 10 Hz` into system diagnostic logs. | Live sensor UI updates, user-initiated measurement CSVs, NMEA/IMU telemetry |

---

## 2. Canonical UTC Time Primitive

1. **Strict UTC Inside the Device:** Hardware RTC (`PCF85063`), POSIX system clock (`gettimeofday()`), NTP sync, GNSS sync, diagnostic logs, and measurement CSV files operate strictly in **UTC**.
2. **Local Time Strictly for Display:** UI time rendering applies `minutesOffsetToUTC` (signed minutes, e.g. `-300` for EST, `-240` for EDT) and `timezone_label` from `settings.json`.
3. **Self-Contained Offset on Every Log Record:** Every `FICLOG L1` line carries `utcOff` as an explicit field (`-300`, `0`, or `UNK` before settings load) so any excerpt can be converted to local time accurately across DST transitions without external metadata lookups.
4. **Two-Stage Boot Logging & Retroactive UTC Reconstruction:**
   - Stage 1 (`fic_log_ctrl_early_init()` at line 1 of `setup()`): buffers `L1` records in PSRAM before I2C, RTC, SD, or `settings.json` exist using `ts_utc = BOOT+SSSSS.mmms` and `utcOff = UNK`.
   - Stage 2 (`fic_log_ctrl_note_clock_sync()` + `fic_log_ctrl_activate_sd()`): after RTC/NTP/GNSS sync and SD mount, drains all buffered `BOOT+...` records into `/logs/session_<ts>.log` and emits an `HDR` `BOOT_SYNC` anchor carrying both `ts_utc` and `up_ms`, allowing playback tools (`fic_debug_cli.py parse-log`) to compute exact UTC timestamps retroactively for early-boot records.

---

## 3. Wire & Storage Record Format (`FICLOG L1`)

Inspired by multi-delimiter telemetry protocols (`|` -> `;` -> `,`), every record is a single newline-terminated, pure 7-bit ASCII line with **10 pipe-delimited fields**:

```text
L1|<seq>|<ts_utc>|<utcOff>|<app>|<fw>|<rec_type>|<lvl>|<cat>|<payload>
```

| Index | Field | Values / Format | Notes |
| :---: | :--- | :--- | :--- |
| 0 | `log_ver` | `L1` | Sync prefix & schema version (`split("\|", 9)`). Lines not starting with `L1\|` are ESP32 ROM noise. |
| 1 | `seq` | Monotonic unsigned integer (`1..N`) | Resets per boot. Detects UART drops (`seq` gaps), disambiguates same-ms lines, detects silent reboots. |
| 2 | `ts_utc` | `YYYY-MM-DDTHH:MM:SS.mmmZ` or `BOOT+SSSSS.mmms` | Zero-I2C `gettimeofday()` / `esp_timer_get_time()`. |
| 3 | `utcOff` | Signed integer minutes (`-300`, `0`, `60`) or `UNK` | From canonical `settings.json` `minutesOffsetToUTC`. |
| 4 | `app` | `RTK`, `MFS`, `DPM`, `FIC` | Instrument identifier. |
| 5 | `fw` | SemVer string (e.g. `0.2.0`) | Firmware version (`fic` core version is emitted in `HDR`). |
| 6 | `rec_type` | `HDR`, `LIFE`, `FLT`, `EVT`, `AGG`, `CMD`, `DBG`, `RAW` | Retention & interpretation class. |
| 7 | `lvl` | `ERR`, `WARN`, `INFO`, `DBG`, `TRACE` | Severity level (`OFF` disables emission). |
| 8 | `cat` | `SYS`, `I2C`, `DISP`, `TOUCH`, `UI`, `SENS`, `STOR`, `NET`, `BLE`, `CMD`, `APP0..APP5` | Mapped from 16-bit category bitmask. |
| 9 | `payload` | `;`-delimited `k=v` pairs (`, ` for list values) | Values sanitized (`\|`->`/`, `;`->`,`, CR/LF->space); sensitive keys redacted to `***`. |

### Sanitization & Secret Redaction Guarantees
* Any stray `|` in payload becomes `/`; `\r` and `\n` become spaces; non-ASCII bytes are replaced with `?`. When passing free text into `k=v`, `;` in dynamic values is replaced with `,`.
* Keys containing `pass`, `pwd`, `token`, `secret`, or `key` (case-insensitive, excluding `hotkey`/`key_id`) automatically redact their value to `***` in both `CMD` audit logs and `HDR`/`EVT` records.

### Append-Only Key Registry (`L1`)
Released key names keep permanent semantic meaning (add new keys or deprecate old ones; never repurpose):
* `HDR`: `phase` (`BOOT_SYNC`, `CLK_STEP`, `TZ_SET`, `OPEN`), `ts_src` (`BOOT`, `RTC`, `NTP`, `GNSS`), `up_ms`, `step_ms`, `fic`, `tz`, `board`, `dev`, `reset`.
* `LIFE`: `ev` (`BIRTH`, `BOOT`, `FW_UPG`, `CAL`, `HW_CHG`), `dev`, `boot_n`, `abn_n`, `up_min`, `prev_fw`, `new_fw`, `i2c_old`, `i2c_new`, `cal_n`.
* `FLT`: `err`, `reason`, `last_tile`, `last_phase`, `abn_n`, `min_dram`, `bus`, `addr`, `action`, `suppressed`.
* `CMD`: `cid`, `src` (`SER`, `HTTP`, `BLE`), `cmd`, `res` (`OK`, `ERR`).
* `AGG`: `win_s`, `n`, `dram`, `i2c0_err`, `heals`, plus instrument summary keys (`dp_min`, `dp_max`, `dp_mean`, etc.).

---

## 4. Three-Layer Birth & Life Record (`fic_device_life`)

1. **Read-Only Factory Identity:** Uses `esp_efuse_mac_get_default()` (`EFUSE_BLK1` 48-bit MAC, strictly read-only) formatted as uppercase 12-hex `device_id`.
2. **Wear-Leveled NVS Ledger (`"fic_life"`, `~96 B`):** Tracks `first_boot_utc`, `boot_count`, `abnormal_reset_count`, `total_uptime_min`, `fw_update_count`, `last_fw_ver`, `cal_count`, `last_cal_utc`, `i2c_present_mask`, `total_faults`, `total_shots`, `total_recs`.
3. **RGB-Safe `RTC_NOINIT_ATTR` Breadcrumb (`~64 B`):** Updates `session_uptime_s`, `last_tile`, `min_dram_free`, and `last_phase` strictly in RAM while the display runs (zero NVS Flash writes during live RGB LCD scan!). Rolls into NVS cleanly at boot before display init, on calibration/settings save, or on clean `REBOOT`.
4. **Never-Pruned `/logs/lifecycle.log`:** `LIFE` records (firmware updates, hardware presence changes, calibrations, abnormal resets) append to `/logs/lifecycle.log` on MicroSD independently of rotating session logs.

---

## 5. Logging Policy, Backpressure & Storage Protection

* **No Continuous `FFat` File Logging:** Diagnostic session/lifecycle file logs write **only to MicroSD** (`SD_MMC`/`SD`). Internal SPI Flash `FFat` is reserved for settings recovery, portal fallback, and explicit user-triggered screenshots.
* **Rotation & Space Guard:** Active session logs rotate at `2 MB`, retain at most `20` session files (`session_*.log`), and pause automatically if SD free space falls below `64 MB` (emitting one `FLT` alert).
* **Priority Backpressure:** If PSRAM SD ring fill exceeds `75%`, `DBG` and `RAW` records are shed first (`dropped_dbg` incremented in `HEALTH`), preserving `LIFE`, `FLT`, `EVT`, `AGG`, and `CMD`.
* **Auto-Expiring Debug Leases:** Raising serial or SD log level above `INFO` (`DBG`/`TRACE`) sets a `ttl_s` timer (default `300 s`) that automatically reverts to `INFO` on expiry.
* **Rate Limiting:** Hot error paths use `FIC_LOG_RL(min_ms, ...)` so repeated faults emit once per window with `;suppressed=N`.

---

## 6. Transport-Agnostic Command Router & Virtual UI Control

All transports call one entrypoint (`fic_cmd_execute()`), assigning a monotonic correlation ID `cid` logged via `CMD` records:

* **Core Commands:** `HELP`, `PING`, `VER`, `HEALTH` (JSON), `LIFE` (JSON), `STACK`, `I2C [SCAN|RECOVER]`, `LOGCFG`, `LOGDUMP [n]`, `UI LIST`, `UI TILE <idx>`, `UI ACT <name> [arg]`, `UI TAP <x> <y> [hold_ms]`, `UI SWIPE <x1> <y1> <x2> <y2> [ms]`, `SHOT`, `LS`, `REBOOT`.
* **USB-CDC Serial:** Always active via `fic_cmd_poll_serial(&Serial)`.
* **Wi-Fi HTTP (`fic_web_portal`):**
  * `GET /api/health` and `POST /api/cmd` run **only** while the user-started Web Portal is active **and** `settings.json` sets `"remote_cmd_enabled": true` (default `false`). Optional `"remote_cmd_token"` enforces `X-FIC-Token`.
  * **On-Screen Remote Armed Indicator:** Instruments display a **magenta (`#E040FB`) `REM` status-bar pill** (flashing on command RX) **and a `2 px` magenta perimeter frame** whenever HTTP remote control is armed.
* **BLE `FICP v1.1` (Reserved):** `FICP_FEAT_DIAG_REMOTE = (1UL << 7)`, `FICP_MSG_DIAG_CMD_REQ = 0x40`, `FICP_MSG_DIAG_CMD_RSP = 0x41` are reserved in `fic_ble_protocol.h` for future companion-app integration, honoring BLE/Wi-Fi mutual exclusion.
