# Field Instrument UI Design Standard (`LVGL v9`)

**Applies To:** All ESP32-S3 touch instruments built on `Field_Instrument_Core >= v1.4.0` (standard for all new instruments; existing working UIs on `RTK_Rover`, `Differential_Pressure_Meter`, and `Magnetic_Field_Scanner` are preserved and adopt refinements opportunistically).  
**Companion Guide:** [`project_template.md`](project_template.md)

---

## 1. Navigation & Ergonomics

* **Primary Navigation Pattern (`< Prev | Title | Next >` Bar):** Any instrument with `>= 4` tiles, interactive sliders, pan/zoom charts or maps, or horizontally scrollable button rows **MUST** use a fixed bottom navigation bar (`60 px` target height on `480x640`, `44 px` on `320x480`) with instant tile switching (`LV_ANIM_OFF`):
  * Left button: `< Prev`
  * Center label/button: Active Tile Title (**tap center to jump Home / Tile 0**)
  * Right button: `Next >`
  * *Why:* Swipe-based tileviews fight horizontal sliders, map panning, and scrollable button bars, and cause horizontal tearing on high-pixel-clock RGB/QSPI panels.
* **Narrow-Wand Exception (`<= 200 px` width & `<= 3` tiles, e.g., `MFS` `172x640`):** Horizontal tileview swipe is permitted only when tiles contain no horizontal pan/scroll containers.
* **Touch Target Sizing:** Minimum interactive button height **`40-44 px`** (`38 px` minimum on ultra-narrow `172 px` displays); minimum spacing `>= 6-8 px` between neighboring buttons so gloved or field fingers never misfire.

---

## 2. Neutral Charcoal Dark Palette & Semantic Stateful Buttons

Designed for high contrast outdoors and crisp glare-free bench readability:

### 2.1 Structural Surfaces & Text Tiers
| Role | Hex Color | Usage |
| :--- | :---: | :--- |
| **Screen Background** | `#121417` | Root canvas & tile background (`#1A1A1A` legacy tolerance) |
| **Header / Status Bar** | `#181C22` | Persistent top telemetry bar |
| **Bottom Navigation Bar** | `#1E2229` | `< Prev | Title | Next >` footer chrome |
| **Card Surface** | `#1C2128` | Metric cards, settings tiles, status panels |
| **Card / Divider Border** | `#28323E` | Subtle `1 px` container outline |
| **Track / Neutral Fill** | `#262E3A` | Slider tracks, bar backgrounds, subtle fills |
| **Cyan Highlight Accent** | `#00D8FF` | Active borders, active tile title, cursor/needle highlight |
| **Primary / Secondary / Muted Text** | `#FFFFFF` / `#E0E6ED` / `#CBD5E1` | Numeric readouts, units, labels |
| **Dim / Disabled Text** | `#64748B` | Inactive chevrons, disabled placeholders |

### 2.2 Semantic Stateful Button Colors
Buttons communicate live operational state through fill color alongside crisp uppercase text (`<= 8-12` chars per compact button):

| Semantic State | Hex Color | Meaning / Examples |
| :--- | :---: | :--- |
| **Inactive / Neutral Action** | `#2F3B4C` (Slate) or `#1B6CA8` (Steel Blue) | Idle toggleable button, navigation trigger (`HOLD`, `ZERO`, `Serial: OFF`) |
| **Active / ON / Ready / STA** | `#107C41` (Emerald Green) | Active logging, STA Wi-Fi connected, lever-arm ON, normal nominal state |
| **Connecting / Caution / Imperial** | `#D97706` (Vivid Amber) / `#FBBF24` | `WIFI: CONN`, `IMP` units toggle, `LOW BAT` banner, non-critical warning |
| **Secondary Mode / SoftAP / Direct** | `#7C3AED` (Vivid Violet) | Wi-Fi `SoftAP` hotspot active, `[A: HERE]` direct mode |
| **Stop / Fault / Critical** | `#991B1B` / `#EF4444` (Crimson Red) | Stop action, `CRIT BAT`, out-of-bounds alarm, high cycle count |
| **Remote Control Armed (`REM`)** | `#E040FB` (Magenta) | Reserved exclusively for `REM` top-layer badge & `2 px` border flash |

---

## 3. Typography, Overflow & Pure-ASCII Rules

* **Pure 7-Bit ASCII & Float Formatting (`LV_USE_FLOAT = 0`):**
  * Use plain ASCII in all LVGL strings (`deg`, `+/-`, `->`, `<=`, `>=`, `uT`, `uA`) so built-in Montserrat fonts never render missing glyph boxes.
  * **NEVER** pass `%f` to `lv_label_set_text_fmt()` (`LV_USE_FLOAT = 0` crashes via misaligned `va_arg`). Always format floats with `snprintf()` into a stack/local buffer and call `lv_label_set_text()`.
* **Marquees for Long Single-Line Values:** Long filenames, coordinates, or composite status headers **MUST** use fixed label width + `lv_label_set_long_mode(lbl, LV_LABEL_LONG_SCROLL_CIRCULAR)` instead of multi-line wrapping that shifts adjacent controls.
* **Overflowing Action Toolbars (`fic_ui_widgets.h`):** Place wide button strips inside an `LV_DIR_HOR` flex row and attach non-clickable edge chevrons via `fic_ui_attach_scroll_indicators(row, active_col, dim_col)` so hidden off-screen buttons remain visibly discoverable.

---

## 4. Standard Top-Layer (`lv_layer_top()`) Chrome & Safety Rules

1. **Remote Armed Indicator (`REM`):** When `fic_web_portal_is_remote_cmd_armed()` is true, display a **`2 px` `#E040FB` perimeter border** + **`REM` pill** on `lv_layer_top()` (click-through / non-scrollable, pulsing briefly on incoming HTTP/CLI commands).
2. **Low-Battery Banner (`LOW BAT` / `CRIT BAT`):** Non-blocking top-layer warning pill (`#D97706` at `<= 3.55 V`, `#DC2626` at `<= 3.40 V` when off USB).
3. **Zero Blocking I/O or Mutex Violations on UI Tasks:**
   * Scope bulk widget tree creation inside `heap_caps_malloc_extmem_enable(64)` -> `(4096)` so UI objects reside in Octal PSRAM (`DRAM0` stays free for Wi-Fi/BLE/DMA).
   * Never write to `SD` or `FFat` inside LVGL callbacks (queue flags to Priority-1 `loop()`).
   * Use change-detecting setter wrappers (`strcmp` / `col.full` check before calling `lv_label_set_text()` or `lv_obj_set_style_*()`) so unchanged 10 Hz sensor ticks cause zero redundant invalidations.

---

## 5. Planned `Field_Instrument_Core v1.5.0` Shared UI Primitives

Future core enhancements (reserved in `Plan 2 Section 5`) will promote reusable implementations of this standard into `Field_Instrument_Core/src/display/`:
* `fic_ui_theme.h`: Shared `FIC_COL_*` surface, accent, and stateful button macros.
* `fic_ui_widgets.{h,cpp}`: Change-detecting setters (`fic_ui_set_label_text`, `fic_ui_set_bg_color`, etc.), `< Prev | Title | Next >` nav bar builder, and `lv_layer_top()` `REM` + `LOW BAT` overlay helpers.
