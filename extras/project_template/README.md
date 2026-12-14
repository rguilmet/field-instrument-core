# <Instrument_Name> (`v0.1.0`)

![Version](https://img.shields.io/badge/Version-v0.1.0-blue.svg)
![Core](https://img.shields.io/badge/Field__Instrument__Core-v1.4.0-10b981.svg)

ESP32-S3 field instrument powered by FreeRTOS, LVGL v9, and [`Field_Instrument_Core`](https://github.com/rguilmet/field-instrument-core) (`>= v1.4.0`).

---

## Build, Upload & Security Checks

```powershell
# Compile (zero warnings required)
& "C:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe" compile --fqbn esp32:esp32:esp32s3:UploadSpeed=921600,USBMode=hwcdc,CDCOnBoot=cdc,PSRAM=opi,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB . --warnings default

# Run unit tests & pre-push secret scan
python scripts/install_git_hooks.py
python scripts/check_secrets.py
```

* **Documentation:** [Project Overview](docs/project_overview.md) | [User Manual](docs/user_manual.md) | [Critical Design Review](docs/critical_design_review.md) | [Project Retrospective](docs/project_retrospective.md) | [Scripts](scripts/README.md) | [Changelog](CHANGELOG.md)
