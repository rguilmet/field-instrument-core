# Plan 3: Cyber-Physical, Cloud, Open-Source & Build Acceleration Roadmap

> [!NOTE]
> **Status:** COMPLETE (3A-3D COMPLETE; GATES R1-R4 PASS)  
> **Document Version:** `1.4.0`  
> **Last Updated:** `2026-12-15`  
> **Scope:** `Field_Instrument_Core`, `Field_Instrument_Reference`, `RTK_Rover` (+ `RTKBase` Raspberry Pi Linux LoRa daemon), `Magnetic_Field_Scanner`, `Differential_Pressure_Meter`, `RTK-Rover-Mobile` (`fic-ble-sdk`), `space-weather-monitor`, global Antigravity plugin (`<USER_HOME>/.gemini/config/plugins/rguilmet-engineering/`), and `engineering-blueprint`.  
> **Related Plans:** [`plan_1_web_portal_ota_and_power.md`](plan_1_web_portal_ota_and_power.md) (`COMPLETE`) | [`plan_2_repo_alignment_and_template.md`](plan_2_repo_alignment_and_template.md) (`COMPLETE`)

---

## 1. Vision & 5-Tier Cyber-Physical System Architecture

This roadmap evolves the lessons proven across `Field_Instrument_Core`, `RTK_Rover`, `Magnetic_Field_Scanner`, `Differential_Pressure_Meter`, `RTK-Rover-Mobile`, and `space-weather-monitor` into a unified, AI-collaborative **5-Tier Cyber-Physical Engineering Platform**:

1. **Tier 1 -- Embedded Real-Time MCU (`ESP32-S3` / FreeRTOS / LVGL v9 / `Field_Instrument_Core`):**
   - Dual-core isolation (Core `0` acquisition/radios, Core `1` LVGL/audio/Loop FS owner), `<= 25%` static `DRAM0`, scoped Octal PSRAM UI allocation, `FICLOG L1` structured telemetry + `fic_device_life` `RTC_NOINIT` crash breadcrumbs, Web Portal v2 offline SPA, dual-layer `FIC_APP_TAG` OTA, and `fic_cmd_router` + `fic_ui_sim` virtual UI injection.
2. **Tier 2 -- Linux SBC / Base Station & Edge Gateways (`RTKBase` Raspberry Pi):**
   - **Current `RTKBase` Coverage:**
     - Instrument-coupled Architecture 2B LoRa base-station daemon and deployment reside in `RTK_Rover/scripts/` (`e220_pacer.py v3.7.1`, `e220-pacer.service` reading `/etc/default/e220-pacer`, LF-enforced `update_e220_pacer.sh`, `set_e220_power.py v1.1.0`, and `stage2_bench_verify.py v1.0.3` `--mode pi-bench` / `pi-feeder`).
     - Shared receiver/radio provisioning & RF spectrum utilities live in `Field_Instrument_Core/extras/tools/` (`um98x/setup_um98x.py v1.3.0 --device um980` for the RTKBase GNSS receiver, plus `e220/{setup_e220.py, scan_e220_channels.py, bench_e220_multirate.py, test_e220_link.py}` supporting both Raspberry Pi BCM GPIO lines and USB-FTDI serial adapters).
     - Private base monument coordinates, SSH hostnames, NTRIP mountpoint credentials, and callsigns remain strictly isolated in `RTK_Rover_Private` and Pi `/etc/default/e220-pacer`.
   - **Standardized Future Gateway Pattern:** Codify `EnvironmentFile=/etc/default/<svc>`, `Restart=on-failure`, least-privilege service accounts, atomic `.tmp -> os.replace()` runtime state files, structured `journald` / `FICLOG`-compatible KPI logs, and offline `--self-test` verification without requiring physical GPIO pins on developer workstations.
3. **Tier 3 -- Mobile Companion (`Android` / Kotlin / Jetpack Compose / BLE `FICP`):**
   - `RTK-Rover-Mobile` and the extracted `fic-ble-sdk` (`FICP` `0xAA 0x55` + `CRC16-CCITT` framing), structured to scale cleanly across future instruments without duplicating transport or state-sync code.
4. **Tier 4 -- Web, Desktop & Cloud Infrastructure (`space-weather-monitor`, Web Portal v2 SPA, `Cloudflare` / `GCP` / `AWS` / `Azure`):**
   - Offline-first field SPAs paired with zero-trust, rate-limited edge/cloud ingestion and static/cached delivery architectures that prevent denial-of-wallet risk on open-source public deployments.
5. **Tier 5 -- Electrical & Parametric Mechanical Co-Design:**
   - Pin, power, and parallel I2C pull-up budgets in `docs/schematics/`; dual-representation `CadQuery` + `OpenSCAD` Manifold enclosures (`0.0000 mm^3` hardware interference gate, STEP AP214, AutoCAD R2010 DXF); and `Field_Instrument_Reference` vendor datasheet archives paired with authored `2-4 KB` Markdown register & quirk digests (such as [`e220-reference.md`](../e220-reference.md)).

---

## 2. Antigravity Customization & Multi-Environment Workspace Organization

### 2.1 3-Layer Customization Hierarchy
To prevent project-specific rules (`RTK_Rover` `UM982`/`E220`/COGO constraints) from crowding Antigravity's `24 KB` per-file / `20,000`-token aggregate always-on rule budget across sibling projects, standardize on three clean layers:

| Layer | Location | Token Behavior | What Lives Here |
| :--- | :--- | :--- | :--- |
| **1. Global Personal Plugin** | `<USER_HOME>/.gemini/config/plugins/rguilmet-engineering/` | Slim `rules/AGENTS.md` (`~2-3 KB`) always on; `skills/` loaded strictly on demand via progressive disclosure | Universal engineering standards, `eng-session-handoff`, `eng-project-bootstrap`, `agy-session-metrics`, `cad-enclosure-pipeline`, `fic-firmware-release`, `fic-bench-triage` |
| **2. Domain / Repo Rules** | `<Repo>/AGENTS.md` or `GEMINI.md` | Active only inside matching directory trees | `<ARDUINO_SKETCHBOOK>/AGENTS.md` (ESP32-S3 / `Field_Instrument_Core` shared invariants only); `RTK_Rover/GEMINI.md` (`UM982 CRC24Q`, `E220 AUX`, WGS84 `double` only) |
| **3. Ephemeral Repo `.agents/`** | `<Repo>/.agents/` (`.gitignore`'d) | Loaded manually during handoffs / audits | Live `session_handoff.md`, `hyper-context-anchor.md`, `metrics/session_scorecard.csv` (never copy-pasted skill scripts) |

### 2.2 Directory & Multi-Root Workspace Layout
* **Current Laptop (Zero Toolchain Disruption):** Keep `Field_Instrument_Core` inside `<ARDUINO_SKETCHBOOK>/libraries/` so Arduino IDE 2.x and `arduino-cli` resolve `<Field_Instrument_Core.h>` natively. Pair cross-stack repositories (`RTK_Rover` + `Field_Instrument_Core` + `RTK-Rover-Mobile`) via saved VS Code / Antigravity `.code-workspace` files.
* **Future Workstation Migration (`C:\dev\`):** Consolidate repositories under `C:\dev\{engineering-blueprint, embedded\arduino, mobile, apps}` with Arduino `sketchbook.path` pointed to `C:\dev\embedded\arduino`, establishing one clean top-level Windows Defender exclusion and backup boundary.

---

## 3. Phased Multi-Session Execution Roadmap (Sub-Plans 3A -> 3D)

### Sub-Plan 3A (Session #1) -- Fast Build & Smart Cross-Project CI (`ci_compile_all.ps1 v2.0`) -- COMPLETE
**Model / Effort:** `Orchestrator Neon (High)` | **Escalate (2-strike):** `Orchestrator Carbon` or `Orchestrator Opus`

1. **Compiler Object Cache (`ccache` 4.14.4) + `platform.local.txt`:**
   - Installed `ccache 4.14.4` and created [`extras/tools/setup_esp32_ccache.ps1`](../../extras/tools/setup_esp32_ccache.ps1) (`v1.0.0`) to write a non-destructive `platform.local.txt` inside `%LOCALAPPDATA%\Arduino15\packages\esp32\hardware\esp32\3.3.12\` (`hash_dir=false`, `compression=true`, `compression_level=1`, `max_size=4.0G`, `sloppiness=include_file_mtime,include_file_ctime,locale`).
2. **Persistent `--build-path` & Windows Defender Exclusions:**
   - Upgraded [`extras/ci_compile_all.ps1`](../../extras/ci_compile_all.ps1) to `v2.0.0` passing persistent per-target `--build-path C:\ArduinoBuildCache\sketches\<Label>` (`-BuildCacheRoot` configurable), `-Clean`, `-BaseRef`, `-Force`, and `-Jobs 2` default, plus printing the Administrator `Add-MpPreference` Windows Defender exclusion command for `C:\ArduinoBuildCache`, `Arduino15\packages\esp32\tools`, and `Arduino15\packages\esp32\hardware\esp32`.
3. **Git Diff Smart Skipping & Always-On Fast Gates:**
   - Inspects working-tree + upstream/`-BaseRef` diffs in `ci_compile_all.ps1`: skips `arduino-cli` compiles when zero `.ino/.c/.cpp/.h/.hpp/.s/lv_conf.h/partitions.csv/library.properties/build_opt.h/sdkconfig` firmware-affecting files changed (unless `-Force`, `-Clean`, or `-ExportDir` is passed), while always running `check_secrets.py`, `run_tests.py`, and `py_compile`.
   - Standardizes the 2-stage development funnel: fast `xtensa-esp32s3-elf-g++ -fsyntax-only` (`run_tests.py`) + single-target (`-Target Core`) inner loop during active coding, reserving `-Target All -Force` for release sign-off.
4. **Measured Benchmarks (`i7-6700HQ`, `-Jobs 2`, pre-Defender exclusion):**

| Run Mode | Target | Time (s) | DRAM0 | ccache Stats | Notes |
| :--- | :--- | :---: | :---: | :--- | :--- |
| Cold (`ccache -C -z`) | `CoreSmoke_35B` | `2373.32` | `59500 B (18%)` | `0/796` (`0%`, miss `796`) | Clean cache & build-path baseline |
| Cross-sketch (fresh build-path) | `Differential_Pressure_Meter` | `2161.23` | `58480 B (17%)` | `239/816` (`29.3%`, preproc `239`) | ESP32 Core + non-LVGL Core hit cross-sketch |
| Cross-sketch (fresh build-path) | `Magnetic_Field_Scanner` | `2092.96` | `60496 B (18%)` | `239/807` (`29.6%`, preproc `239`) | Sketch-local `<Sketch>/lv_conf.h` separates LVGL keys |
| Cross-sketch (fresh build-path) | `RTK_Rover` | `2453.57` | `77436 B (23%)` | `243/833` (`29.2%`, preproc `243`) | `0` warnings; `<= 25%` DRAM0 verified |
| Clean-dir `ccache`-warm (`-Clean`) | `CoreSmoke_35B` | `1069.47` | `59500 B (18%)` | `794/796` (`99.7%`, direct `794`) | `2.22x` speedup vs cold even pre-Defender exclusion |
| Incremental warm (`-Target All -Force`) | All `4` targets | `635.61` (`195.6` / `149.13` / `141.24` / `145.22`) | `17%-23%` | `100%` direct hits (`794`, `243`, `239`, `239`) | `~12.1x-16.5x` per-sketch speedup vs cold |
| Doc-only smart skip (`-Target All`) | `0` compiled, `4` skipped | `3.87` | n/a | n/a | `check_secrets.py` + `run_tests.py` + `py_compile` (`14` files) |
| Positive trigger (`-Target Core -BaseRef 009e8ee~1`) | `CoreSmoke_35B` | `206.41` | `59500 B (18%)` | `794/794` (`100%`, direct `794`) | Detected `core-src-changed` and compiled cleanly |

> [!NOTE]
> Cross-sketch hit rate (`29.2%-29.6%`) reflects shared ESP32 Arduino Core and non-LVGL `Field_Instrument_Core` `.o` files reusing preprocessed hits (`239-243` objects) across sketches, while per-sketch `<Sketch>/lv_conf.h` include paths/DWARF debug paths separate LVGL object cache keys per sketch (`99.7%` direct hits on `--clean` rebuilds of the same sketch). Overall `ccache` cumulative storage after all runs: `0.1 GB / 4.0 GB` (`60.15%` overall hits).

> **[MODEL / EFFORT CHECKPOINT]** Start Sub-Plan 3B in a fresh session with **`Orchestrator Neon (High)`** (or **`Orchestrator Carbon (High)`**).

---

### Sub-Plan 3B (Session #2) -- Global Engineering Plugin, Generalized Skills & Cloud/IoT `check_secrets.py v2.0.0` -- COMPLETE
**Model / Effort:** `Orchestrator Neon (High)` (or `Orchestrator Carbon (High)`) | **Escalate (2-strike):** `Orchestrator Carbon` or `Orchestrator Opus`

1. **Author Global Personal Plugin (`<USER_HOME>/.gemini/config/plugins/rguilmet-engineering/`):**
   - Created `plugin.json`, `README.md`, and slim universal `rules/AGENTS.md` (`2,995 B`, pure 7-bit ASCII).
   - Authored generalized progressive-disclosure skills:
     - `eng-session-handoff`: Multi-repo status, tiered docs sync, metrics logging, and secret gate across Embedded, Linux SBC, Android, Python, and Web/Cloud repos.
     - `eng-project-bootstrap`: Standard starter repo scaffolding (`.gitignore`, `.gitattributes`, `check_secrets.py v2.0.0`, `install_git_hooks.py`, `CITATION.cff`, `LICENSE`, `CHANGELOG.md`).
     - `fic-firmware-release`: Parameterized for any `Field_Instrument_Core` ESP32-S3 instrument (`RTK`, `MFS`, `DPM`, future boards) with configurable `COM` port and `FW_SEMVER` symbol.
     - `fic-bench-triage`: Shared `FICLOG L1`, `triage-bundle`, `DRAM0`, and `I2C` recovery playbook with optional `RTKBase` / `E220` / `UM982` module guidance.
     - `cad-enclosure-pipeline`: Reusable `CadQuery` + `OpenSCAD` Manifold + STEP AP214 + DXF R2010 + interference audit skill.
     - `agy-session-metrics`: Migrated from workspace `.agents/skills/` into the global plugin with auto-discovering `metrics.ps1` (`-WorkspaceRoot` support).
2. **Decouple Sketchbook Rules:**
   - Replaced `<ARDUINO_SKETCHBOOK>/AGENTS.md` (`3,906 B`) with shared `Field_Instrument_Core` / ESP32-S3 invariants only and removed the global `@[...]` import of `RTK_Rover/GEMINI.md` so `RTK_Rover`-specific constraints apply strictly inside `RTK_Rover/`.
3. **Upgrade Canonical `check_secrets.py -> v2.0.0`:**
   - Extended `extras/project_template/scripts/check_secrets.py` (synced verbatim to `scripts/check_secrets.py`) and updated `extras/project_template/.gitignore` (`.env*`, `.dev.vars*`, `*.tfstate*`) with detection for:
     - **GCP / Firebase:** `AIza...` API keys, `service_account` JSON blocks, `private_key_id`, `GOCSPX-...` OAuth secrets, `client_secret`, `google-services.json`, `GoogleService-Info.plist`, `firebase_options.dart`.
     - **Cloudflare:** API/Tunnel/R2 tokens, `eyJhIjoi...` Tunnel tokens, Origin CA keys, `.dev.vars*`, `wrangler.secrets.*`.
     - **Azure & AWS:** Storage connection strings, SAS tokens, `SharedAccessKey`, `AZURE_CLIENT_SECRET`, `AKIA`/`ASIA`/`ABIA`/`ACCA` & STS/secret keys, `*.tfstate*`.
     - **Linux SBC / IoT Edge (`RTKBase` & Gateways):** SSH private keys (`id_rsa`, `id_ed25519`, PEM/PuTTY blocks), `.env*`, `etc/default/*`, shell/JSON MQTT/NTRIP/Bearer credentials, RFC1918/Tailscale CGNAT IPs (preserving `192.168.4.0/1`), private LAN/Tailscale hostnames, and remote `ssh`/`scp` commands.
   - Scrubbed 3 legacy bench IP strings in `Field_Instrument_Core` (`plan_1_web_portal_ota_and_power.md`, `fic_ota_push.py v1.0.1`, `fic_debug_cli.py v1.0.1`) and wrapped unit-test fixtures cleanly (`test_fic_core.cpp`, `run_tests.py v1.5.0`), verified by `CheckSecretsV2Tests` (`8/8` Python unit tests passing).

> **[MODEL / EFFORT CHECKPOINT]** Start Sub-Plan 3C in a fresh session with **`Orchestrator Carbon (High)`** (optional `/grill-me` kickoff to finalize license and architecture edge cases).

---

### Sub-Plan 3C (Session #3) -- Cyber-Physical, Cloud & Open-Source Engineering Playbook (`engineering-blueprint`) -- COMPLETE
**Model / Effort:** `Orchestrator Carbon (High)` / `Orchestrator Neon (High)` | **Escalate (2-strike):** `Orchestrator Opus`

Created and published **`C:\dev\engineering-blueprint`** (`https://github.com/rguilmet/engineering-blueprint`, `v1.0.0`, commit `b44c225`, `71` tracked files, dual `MIT` for `scaffolds/` & `scripts/` + `CC-BY-4.0` for playbook docs, attributed to `Roland Guilmet (rguilmet)` with `CITATION.cff`):

1. **Guiding Principles & AI-Collaborative Engineering (`principles/ai_collaborative_engineering.md`):**
   - Glass-Box observability (`HEALTH` JSON, deterministic snapshots, virtual UI/input injection, offline `--self-test`), root-cause verification at physical/binary boundaries, CAD/PCB/firmware/protocol SSOT datums, 3-layer AI customization hierarchy, and strict code/data/secret isolation.
2. **Multi-Domain Style Guides (`style-guides/`):**
   - **Embedded C/C++17 (`embedded-esp32s3-cpp17.md`):** `DRAM0 <= 25%`, scoped PSRAM allocation, core/priority separation, `LV_USE_FLOAT = 0`, 64-bit geodesy, pure 7-bit ASCII, `0` warnings, `<= 800` lines/file.
   - **Linux SBC / Edge Daemon (`linux-sbc-systemd.md`):** Python/`systemd` `EnvironmentFile` isolation, LF line endings, atomic `.tmp -> os.replace()` state writes, hardware-free `--self-test` mode, structured logs.
   - **Python 3 Tooling (`python-tooling.md`):** Stdlib-first CI utilities, `__filename__`/`__version__` startup banner, `--dry-run` defaults on mutating tools.
   - **Mobile (`mobile-kotlin-compose-ble.md`) & Web/Cloud (`web-cloud-typescript-vite.md`):** `:fic-ble-sdk` vs. `:app` separation, unidirectional `StateFlow` synced to `state_rev`; strict TypeScript + Vite default for greenfield apps (explicitly retaining JS ESM for `space-weather-monitor`), symmetric MVC, XSS/CSV safety, and `npm run verify`.
   - **Electrical & Mechanical Co-Design (`electrical-mechanical-codesign.md`):** Schematic/power/parallel I2C pull-up checklists and `CadQuery` + `OpenSCAD` Manifold B-Rep/CSG parity (`0.0000 mm^3` interference gate).
3. **Reusable Design Pattern Toolbox (`patterns/`):**
   - `ficlog-l1-and-device-life.md`, `remote-control-and-ui-sim.md` (dual-transport command router + `fic_ui_sim` + magenta `#E040FB` `REM` consent indicator), `cross-core-and-fs-handshakes.md`, `ota-dual-layer-and-signed-wan.md` (dual-layer `FIC_APP_TAG` + signed WAN OTA), and `ficp-binary-framing.md`.
4. **IoT-to-Cloud Zero-Trust & FinOps Cybersecurity Architecture (`security/iot-cloud-zero-trust-finops.md`):**
   - Per-device identity & scoped gateway tokens (zero master cloud keys in MCU flash/`settings.json`/browser bundles), Ed25519/ECDSA signed WAN OTA manifests + `esp_crt_bundle_attach`, read-only telemetry vs. physical-consent control separation, least-privilege `Cloudflare` / `GCP` / `AWS` / `Azure` gateway matrix, edge rate-limiting & Denial-of-Wallet budget caps, and lockfile/SBOM/`check_secrets.py v2.0.0` hygiene.
5. **Open-Source Licensing, Creator Recognition & Reference Caches (`licensing/`):**
   - Clean OSI **Multi-Layer License Rubric** (`oss-licensing-and-attribution.md`, intentionally avoiding Non-Commercial licenses): `MIT` (or `Apache-2.0 + NOTICE`) for reusable cores/SDKs/scaffolds, `GPLv3` for flagship turnkey instruments, `CC-BY-4.0` / `CERN-OHL-S v2` for CAD & authored docs, `CITATION.cff.template`, `NOTICE.apache2.template`, `LICENSE-HEADER-DUAL-CAD.md`, and `THIRD_PARTY_VENDOR_NOTICE.md` for `Field_Instrument_Reference` paired with `2-4 KB` authored Markdown register digests.
6. **Multi-Domain Starter Scaffolds (`scaffolds/`) & Automated Verification (`scripts/verify_blueprint.py v1.0.0`):**
   - `embedded-esp32s3-fic/`, `linux-sbc-daemon/` (`daemon_template.py --self-test` `[PASS]`), `android-companion/`, and `web-cloud-app/` (TypeScript + Vite + Vitest + ESLint + Cloudflare Worker proxy), verified pure 7-bit ASCII across all `71` files with active `.git/hooks/pre-push` (`check_secrets.py v2.0.0` `[PASS] 100% CLEAN`).

> **[MODEL / EFFORT CHECKPOINT]** Start Sub-Plan 3D in a fresh session with **`Orchestrator Neon (Medium)`** (or **`Orchestrator Neon (High)`**).

---

### Sub-Plan 3D (Session #4) -- Portfolio Rollout & Open-Source Hygiene -- COMPLETE
**Model / Effort:** `Orchestrator Neon (High)` | **Escalate (2-strike):** `Orchestrator Carbon`

1. **Secrets & Hook Synchronization (`check_secrets.py v2.0.0` + `install_git_hooks.py v1.2.0`):**
   - Synced `check_secrets.py v2.0.0` and active `.git/hooks/pre-push` hooks across all 7 workspace repositories (`Field_Instrument_Core`, `RTK_Rover`, `Magnetic_Field_Scanner`, `Differential_Pressure_Meter`, `RTK-Rover-Mobile`, `space-weather-monitor`, `Field_Instrument_Reference`), matching `engineering-blueprint` (`v1.0.0`).
   - Scrubbed non-placeholder `ntrip_password` defaults in `RTK_Rover` (`README.md`, `settings.json`, `examples/settings.sample.json`), and scrubbed RFC1918 IPv4 literals in `Magnetic_Field_Scanner` (`plan_1_fic_observability_and_remote_control.md`) and `space-weather-monitor` (`tests/sanitize.test.js` -> RFC 5737 `192.0.2.50`).
2. **Licensing, Creator Attribution (`CITATION.cff`) & Pure 7-Bit ASCII Docs:**
   - Added missing dual `MIT`/`CC-BY-4.0` `LICENSE`, `.gitattributes`, and `CITATION.cff` (`Roland Guilmet / rguilmet`) to `RTK-Rover-Mobile` (`v0.5.23`), plus `CITATION.cff` and dual software (`MIT` / `GPL-3.0`) + docs/CAD (`CC-BY-4.0`) attribution sections across `Field_Instrument_Core` (`v1.4.0`), `RTK_Rover` (`v0.16.0`), `Magnetic_Field_Scanner` (`v6.2.1`), `Differential_Pressure_Meter` (`v0.3.2`), `space-weather-monitor` (`v8.21.2`), and `Field_Instrument_Reference` (`v1.1.0`).
   - Normalized all tracked `.md`, `.cff`, `.txt`, and `LICENSE` files across all 8 public repositories to pure 7-bit ASCII.
3. **Vendor PDF Consolidation (`Field_Instrument_Reference`):**
   - Updated `Field_Instrument_Reference` `LICENSE` and `README.md` with the explicit Third-Party Vendor Copyright & Interoperability Reference Notice (including NDA & takedown policies) and `CITATION.cff`.
   - Migrated the remaining 4 Waveshare 3.5B vendor PDFs out of `RTK_Rover/docs/` into `Field_Instrument_Reference/datasheets/Waveshare-ESP32-S3-Touch-LCD-3.5B/` (`10` files total), leaving zero vendor PDFs in `RTK_Rover`.
4. **Domain Alignment & Multi-Root Workspaces:**
   - Aligned `space-weather-monitor` (`AGENTS.md`, `README.md`, `.gitignore`, `tests/sanitize.test.js`) onto `rguilmet-engineering` and `engineering-blueprint` standards while explicitly retaining JS ESM (`npm run verify` `119/119` tests passing).
   - Aligned `RTKBase` deployment artifacts in `RTK_Rover/scripts/` onto `linux-sbc-systemd.md` (`e220_pacer.py v3.8.0` with `os.fsync` atomic JSON + `--self-test` + `--dry-run`, `stage2_bench_verify.py v1.0.4 --self-test` `7/7`, `e220-pacer.env.example`, `e220-pacer.service` `NoNewPrivileges=true`, `update_e220_pacer.sh --dry-run`).
   - Generated saved Multi-Root `.code-workspace` manifests (`RTK-System.code-workspace`, `Field-Instruments-Portfolio.code-workspace`, and tracked portable `Field_Instrument_Core/extras/workspaces/RTK-System.code-workspace`).

---

## 4. Master Verification Gates (`R1..R4`)

| Gate | Sub-Plan | Pass Criteria |
| :--- | :--- | :--- |
| **`R1` Build Speed & Smart CI Gate** | `3A` | **PASS** -- `ccache 4.14.4` + persistent `--build-path` active; doc-only `ci_compile_all.ps1` finished in `3.87 s` (`< 10 s`); `--clean` `ccache`-warm rebuild `2.22x` (`99.7%` hits); incremental warm `-Target All -Force` `~12.1x-16.5x` per-sketch with `0` warnings and `DRAM0 17%-23%` (`<= 25%`). |
| **`R2` Global Plugin & Cloud Secret Gate** | `3B` | **PASS** -- `rguilmet-engineering` (`rules/AGENTS.md` `2,995 B` + 6 skills) active via `GetAllPlugins` across `Arduino`, `Android`, and `dev`; `<ARDUINO_SKETCHBOOK>/AGENTS.md` decoupled (`0` `RTK_Rover/GEMINI.md` imports); `check_secrets.py v2.0.0` `[PASS] 100% CLEAN` (`157` files), `run_tests.py v1.5.0` `8/8` tests + C++17 `-Wall -Wextra -Werror` syntax pass, `ci_compile_all.ps1 -Target All` passed in `4.54 s`. |
| **`R3` Playbook Completeness Gate** | `3C` | **PASS** -- `C:\dev\engineering-blueprint` (`v1.0.0`, `https://github.com/rguilmet/engineering-blueprint`, commit `b44c225`) pushed cleanly to `origin/main`; `verify_blueprint.py v1.0.0` passed (`48` required files, pure 7-bit ASCII & LF check across `71` files, `CITATION.cff` keys, `py_compile` on `4` Python files, `daemon_template.py --self-test`); `check_secrets.py v2.0.0` `[PASS] 100% CLEAN` (`71` files). |
| **`R4` Portfolio Hygiene Gate** | `3D` | **PASS** -- All `8/8` public repos (`Field_Instrument_Core`, `RTK_Rover`, `Magnetic_Field_Scanner`, `Differential_Pressure_Meter`, `RTK-Rover-Mobile`, `space-weather-monitor`, `Field_Instrument_Reference`, `engineering-blueprint`) verified with `LICENSE`, `CITATION.cff`, `check_secrets.py v2.0.0` `[PASS] 100% CLEAN`, active `.git/hooks/pre-push`, pure 7-bit ASCII docs, `0` vendor PDFs in `RTK_Rover/docs/`, `e220_pacer.py --self-test` + `stage2_bench_verify.py --self-test` (`7/7`), `space-weather-monitor` `npm run verify` (`119/119`), `ci_compile_all.ps1 -Target All`, valid `.code-workspace` JSON, and clean `main...origin/main`. |

---

## 5. Ready-to-Paste Session Kickoff Prompts (Sub-Plans 3A -> 3D)

### Session #1 (Sub-Plan 3A -- COMPLETE)

Open a new conversation in `<ARDUINO_SKETCHBOOK>` with **`Orchestrator Neon (High)`** selected and paste:

```text
Read libraries/Field_Instrument_Core/docs/plans/plan_3_ecosystem_engineering_roadmap.md and execute Sub-Plan 3A (Fast Build & Smart Cross-Project CI: ci_compile_all.ps1 v2.0) for my current i7-6700HQ Windows laptop (25 GB commit limit):
1. Install/configure ccache (or sccache) and wire a non-destructive platform.local.txt for esp32 3.3.12 so LVGL and Core .o files cache across CoreSmoke_35B, RTK_Rover, Magnetic_Field_Scanner, and Differential_Pressure_Meter.
2. Add persistent per-sketch --build-path under C:\ArduinoBuildCache\sketches\<Label> (and give me the exact PowerShell command to exclude C:\ArduinoBuildCache and Arduino15 esp32 tools in Windows Defender).
3. Add Git path-filtered smart compile skipping (skip arduino-cli compile when zero .ino/.c/.cpp/.h/.hpp/lv_conf.h/partitions.csv/library.properties files changed unless -Force is passed, while always running check_secrets.py and run_tests.py) and default -Jobs 2.
4. Benchmark doc-only skip, warm cached build, and cross-sketch cache hit rate, then commit and push Field_Instrument_Core.
```

### Session #2 (Sub-Plan 3B -- COMPLETE)

Open a new conversation in `<ARDUINO_SKETCHBOOK>` with **`Orchestrator Neon (High)`** (or **`Orchestrator Carbon (High)`**) selected and paste:

```text
Read libraries/Field_Instrument_Core/docs/plans/plan_3_ecosystem_engineering_roadmap.md and execute Sub-Plan 3B (Global Engineering Plugin, Generalized Skills & Cloud/IoT check_secrets.py v2.0.0) to pass Gate R2:
1. Author the global personal Antigravity plugin under <USER_HOME>/.gemini/config/plugins/rguilmet-engineering/ (plugin.json, slim ~2-3 KB universal rules/AGENTS.md, and progressive-disclosure skills: eng-session-handoff, eng-project-bootstrap, fic-firmware-release, fic-bench-triage, cad-enclosure-pipeline, plus agy-session-metrics).
2. Decouple sketchbook rules: trim AGENTS.md at the Arduino sketchbook root to shared Field_Instrument_Core / ESP32-S3 invariants only and remove any global import of RTK_Rover/GEMINI.md so RTK_Rover-specific constraints apply strictly inside RTK_Rover/.
3. Upgrade canonical check_secrets.py to v2.0.0 in Field_Instrument_Core (extras/project_template/scripts/check_secrets.py and scripts/check_secrets.py) covering GCP/Firebase, Cloudflare, Azure, AWS, and Linux SBC / IoT edge (SSH private keys, .env*, /etc/default/*, MQTT/NTRIP/Bearer tokens, private IP/hostname leaks), with expanded unit tests in extras/unit_tests/run_tests.py.
4. Verify Gate R2 (run ci_compile_all.ps1 -Target All, verify plugin discovery/rule decoupling, confirm check_secrets.py v2.0.0 unit tests pass), update plan_3_ecosystem_engineering_roadmap.md (mark 3B COMPLETE and Gate R2 PASS), then commit and push Field_Instrument_Core.
```

### Session #3 (Sub-Plan 3C -- COMPLETE)

Open a new conversation in `<DEV_ROOT>` with **`Orchestrator Carbon (High)`** selected (optional `/grill-me` kickoff to finalize license and architecture edge cases) and paste:

```text
Read <ARDUINO_SKETCHBOOK>/libraries/Field_Instrument_Core/docs/plans/plan_3_ecosystem_engineering_roadmap.md and execute Sub-Plan 3C (Cyber-Physical, Cloud & Open-Source Engineering Playbook: engineering-blueprint) to pass Gate R3:
1. Initialize the version-controlled <DEV_ROOT>/engineering-blueprint repository with multi-domain style guides (Embedded C/C++17 ESP32-S3/FreeRTOS/LVGL, Linux SBC systemd daemon, Python 3 tooling, Mobile Kotlin/Compose/BLE, Web/Cloud TypeScript/Vite, and Electrical/Mechanical co-design).
2. Document the reusable design pattern toolbox (FICLOG L1 + device_life, dual-transport command router + fic_ui_sim + REM consent indicator, lock-free cross-core handshakes, dual-layer FIC_APP_TAG + signed WAN OTA, and FICP binary framing).
3. Author the IoT-to-Cloud Zero-Trust & FinOps Cybersecurity Architecture guide and the Open-Source Licensing & Creator Recognition templates (MIT/Apache-2.0/GPLv3 software rubric, CC-BY-4.0 / CERN-OHL for CAD & docs, CITATION.cff, and Third-Party Vendor Reference Cache Notice).
4. Create all 4 clean starter scaffolds (Embedded Firmware, Linux SBC systemd Daemon, Android Companion, Web/Cloud App), run check_secrets.py v2.0.0 ([PASS] 100% CLEAN), verify Gate R3, update plan_3_ecosystem_engineering_roadmap.md (mark 3C COMPLETE and Gate R3 PASS), and commit/push.
```

### Session #4 (Sub-Plan 3D -- COMPLETE)

Open a new conversation in `<ARDUINO_SKETCHBOOK>` with **`Orchestrator Neon (Medium)`** (or **`Orchestrator Neon (High)`**) selected and paste:

```text
Read libraries/Field_Instrument_Core/docs/plans/plan_3_ecosystem_engineering_roadmap.md and execute Sub-Plan 3D (Portfolio Rollout & Open-Source Hygiene) to pass Gate R4:
1. Sync check_secrets.py v2.0.0 and active .git/hooks/pre-push hooks across Field_Instrument_Core, RTK_Rover, Magnetic_Field_Scanner, Differential_Pressure_Meter, RTK-Rover-Mobile, space-weather-monitor, and Field_Instrument_Reference.
2. Add missing LICENSE and CITATION.cff to RTK-Rover-Mobile, plus CITATION.cff and dual software / CAD-doc (CC-BY-4.0) attribution notes across all public instrument repos.
3. Update Field_Instrument_Reference LICENSE / README.md with the explicit Third-Party Vendor Copyright & Interoperability Reference Notice, and verify zero duplicate vendor PDFs remain tracked inside RTK_Rover/docs/.
4. Align space-weather-monitor and RTKBase deployment docs/scripts (e220_pacer.py --self-test & stage2_bench_verify.py --self-test) onto the global plugin & engineering-blueprint standards, generate saved Multi-Root .code-workspace manifests (RTK-System.code-workspace), verify Gate R4 across every public repo, mark Plan 3 COMPLETE, and commit/push.
```
