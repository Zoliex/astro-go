# AGENTS.md — Astro-Go Repository & Release Guide

Operational reference for coding agents working on **Astro-Go** (`ESP32-S3-WROOM-1-N16R8`, ESP-IDF v5.3, target `astro-go`).

---

## 1. Repository Conventions

- **English-only docs & flasher**: All repository documentation (`README.md`, `CHANGELOG.md`, `BUILDING.md`, `docs/*.md`), release notes, and the entire **`astro-go flasher`** (`astro_studio.py`) GUI must remain **100% in English** (only native language display names such as `Français` and `Deutsch` read from `translations.h` appear in the language dropdown).
- **Casing**: Write `astro-go flasher` and `batocera` in lowercase in documentation.
- **Screenshot placement**: Keep `assets/ui/preview_flasher.png` inside `docs/ASTRO_FLASHER_GUIDE.md` only — do **not** embed it in `README.md`. The `README.md` preview table shows the 4 console `320×240` screenshots (`home_wheel.png`, `game_list.png`, `ingame_sonic.png`, `boot_liftoff.png`).
- **Centralized console localization**: All console UI strings (including Home Wheel tabs `all`, `favorite`, `recent`, `settings`, launcher dialogs, search UI, footer hints, and boot animation text) must live in `components/retro-go/translations.h` (`EN` / `FR` / `DE`). Never hardcode user-facing French/English strings in C or bake translatable labels into static bitmaps.
- **Never commit local/private data**: Never commit personal filesystem paths, usernames, secrets, `*.img`, `*.fw`, `nvs_serial.*`, `SHA256SUMS.txt`, `serial_registry.json`, `astro_studio_config.json`, `*/build/`, or `launcher/managed_components/`.
- **Do not push/tag unless explicitly requested**: Local builds and flashing can be done as needed; commit, tag, and push only when the user asks.

---

## 2. Release / Version Bump Checklist (`X.Y.Z` → `vX.Y.Z`)

Update every file below on **every** release so firmware, previews, docs, and GitHub Actions stay in sync:

| # | File | Required Change |
| :---: | :--- | :--- |
| 1 | `VERSION` | Single line containing `X.Y.Z` (no leading `v`). Used automatically by `rg_tool.py`, `tools/build_boot_assets.py`, and `astro_studio.py`. |
| 2 | `assets/boot_anim/preview_scenes.png` & `assets/screenshots/boot_liftoff.png` | Run `python3 tools/build_boot_assets.py --keep-audio` so the rendered version overlay updates to `vX.Y.Z`. |
| 3 | `assets/ui/preview_flasher.png` | Recapture `astro_studio.py` in dark mode (`1040×675`) using the **real GUI backend** (move window off-screen e.g. `win.move(-5000, -5000)` + `win.grab().save(...)`). **Do not** use `QT_QPA_PLATFORM=offscreen` on Windows (drops Segoe UI glyphs). |
| 4 | `README.md` | Update release badge + link (`vX.Y.Z`), both `astro-go_X.Y.Z_astro-go.img` references, and the `docs/RELEASE_NOTES_vX.Y.Z.md` row in the Documentation table. |
| 5 | `CHANGELOG.md` | Prepend `# Astro-Go X.Y.Z (YYYY-MM-DD)` summarizing all changes since the previous tag. Keep older releases intact below it. |
| 6 | `docs/RELEASE_NOTES_vX.Y.Z.md` | Create new English release notes following the structure of the previous release notes (`raw.githubusercontent.com/Zoliex/astro-go/vX.Y.Z/...`, `astro-go_X.Y.Z_astro-go.img`). Automatically consumed by `.github/workflows/release.yml` when pushing tag `vX.Y.Z`. |
| 7 | `docs/ARCHITECTURE.md` | Update `Astro-Go vX.Y.Z` in the intro line. |
| 8 | `docs/ASTRO_MOBILE_PROTOCOL.md` | Update both `"ver": "X.Y.Z"` JSON examples (`STATUS` and `export_config`). |
| 9 | `BUILDING.md` | Update `astro-go_X.Y.Z_astro-go.img` in the direct `esptool.py` flash example. |

### Conditional Files (update when relevant)

| File | Update When |
| :--- | :--- |
| `components/retro-go/translations.h` | Any new/changed console UI text (`EN` / `FR` / `DE`). Avoid duplicate `[RG_LANG_EN]` keys (e.g. `"Settings"` and `"Options"` already exist). |
| `launcher/main/boot_anim.c` | New non-ASCII character is introduced in boot translations (verify `font5x7[]` contains the Latin-1 glyph). |
| `docs/ASTRO_FLASHER_GUIDE.md` | Changes to `astro_studio.py` UI/workflow or `rg_tool.py` CLI flags (`--serial`, `--lang`, `set-serial`, `set-lang`). |
| `components/retro-go/targets/astro-go/docs/STM32_I2C_PROTOCOL.md` | Changes to the `STM32F103` (`0x42`) I2C frame format, flags, or CRC-8/SMBus contract. |
| `components/retro-go/targets/astro-go/docs/BOOT_ANIMATION.md` | Changes to boot animation stages, sprite grid specs, or `/sd/retro-go/boot/` overrides. |
| `.github/workflows/release.yml` | Changes to build artifacts, ESP-IDF version, or release packaging. |

---

## 3. Build, Flash & Verification

### Full Firmware Build (`astro-go_X.Y.Z_astro-go.img`)

- **Linux / macOS**:
  ```bash
  . ~/esp/v5.3/esp-idf/export.sh
  python3 rg_tool.py build-img --target astro-go
  ```
- **Windows (PowerShell 5.1 — use `;`, never `&&` or `||`)**:
  ```powershell
  $env:IDF_TOOLS_PATH = "<IDF_TOOLS_PATH>"
  . "<IDF_PATH>\export.ps1"
  python rg_tool.py build-img --target astro-go
  ```

### 16 MB Partition Table & Safe App-Only Flash

Always avoid overwriting `0x9000` (`nvs`) during routine app flashes so the device serial (`astro/serial`) and provisioned language (`astro/lang`) are preserved:

| Partition | Offset | Size | Binary |
| :--- | :--- | ---: | :--- |
| `nvs` | `0x009000` | `16 KB` | *(preserve — edit via `rg_tool.py set-serial` / `set-lang`)* |
| `otadata` | `0x00D000` | `8 KB` | *(preserve)* |
| `phy_init` | `0x00F000` | `4 KB` | *(preserve)* |
| `launcher` | `0x010000` | `1280 KB` | `launcher/build/launcher.bin` |
| `retro-core` | `0x150000` | `1280 KB` | `retro-core/build/retro-core.bin` |
| `prboom-go` | `0x290000` | `1024 KB` | `prboom-go/build/prboom-go.bin` |
| `gwenesis` | `0x390000` | `1280 KB` | `gwenesis/build/gwenesis.bin` |
| `fmsx` | `0x4D0000` | `896 KB` | `fmsx/build/fmsx.bin` |

```bash
python3 -m esptool --chip esp32s3 --port <PORT> --baud 921600 write_flash \
  0x010000 launcher/build/launcher.bin \
  0x150000 retro-core/build/retro-core.bin \
  0x290000 prboom-go/build/prboom-go.bin \
  0x390000 gwenesis/build/gwenesis.bin \
  0x4D0000 fmsx/build/fmsx.bin
```

After flashing, verify ~3.5 s of serial boot output at `115200` baud:
- `launcher X.Y.Z` banner and expected `serial: <PCB_SN>-<EFUSE_MAC>`
- `Storage mounted at /sd.`
- `DRV2605L ready at 0x5A` (or `0x5B`)
- `BLE Companion v2.1 ready`

### Python Tooling Checks (when touching `astro_studio.py` or `rg_tool.py`)

```bash
python3 -m py_compile astro_studio.py rg_tool.py
```

Also verify:
- `detect_firmware_languages()` matches `components/retro-go/rg_localization.h` and `translations.h`.
- `resolve_lang()` accepts codes, display names, and numeric IDs (and rejects invalid values).
- `CommandWorker.build_shell_command()` generates valid commands for both Windows and POSIX.
- No leftover non-English UI strings appear in `astro_studio.py`.

---

## 4. Git Tag & Release Procedure

1. Stage and inspect changes:
   ```bash
   git add -A
   git status -s
   ```
2. Scan staged diff to confirm zero personal paths, secrets, or ignored build artifacts (`*.img`, `serial_registry.json`, `astro_studio_config.json`) are included.
3. Commit, create an annotated tag, and push:
   ```bash
   git commit -m "release: Astro-Go vX.Y.Z (<short summary>)"
   git tag -a vX.Y.Z -m "Astro-Go vX.Y.Z"
   git push origin master
   git push origin vX.Y.Z
   ```
4. Pushing `vX.Y.Z` triggers `.github/workflows/release.yml`, which builds `astro-go_X.Y.Z_astro-go.img` + `SHA256SUMS.txt` on `espressif/idf:v5.3` and publishes the GitHub Release using `docs/RELEASE_NOTES_vX.Y.Z.md`.

---

## 5. Key Engineering Gotchas

- **`RG_TEXT_BIGGER` stretches vertically only**: In `components/retro-go/rg_gui.c` (`get_glyph()`), `RG_TEXT_BIGGER` doubles glyph height without scaling width. For crisp large labels (e.g., Home Wheel wordmarks in `launcher/main/gui.c`), render at native 1:1 scale and scale uniformly in both X and Y (`blit_localized_wordmark_le()`).
- **NVS writes are full-partition**: `nvs_partition_gen.py` replaces the entire `0x9000` NVS partition. Always go through `rg_tool.py`'s read-and-merge `flash_nvs_config()` so writing `--serial` preserves `astro/lang` and writing `--lang` preserves `astro/serial`.
- **Deferred `astro/lang_pending` clear**: Keep `astro/lang_pending=1` in NVS until `rg_storage_ready()` is `true` so a provisioned language still syncs into `/sd/retro-go/config/settings.json` on the first boot with an SD card inserted.
- **ESP32-S3 ADC WDT**: Keep `adc_ll_rtc_reset()` before the first `adc1_get_raw()` call in `components/retro-go/rg_input.c` to avoid RTC SAR ADC Interrupt WDT boot-loops after USB/SW resets.
- **DRV2605L addressing**: `components/retro-go/rg_haptic.c` auto-detects `{0x5A, 0x5B}` on shared `I2C_NUM_0` (`SDA=8`, `SCL=9`).
- **USB-driven charging indicator**: `battery.charging` tracks `rg_system_usb_data_connected()` (`250 ms` SOF unplug timeout) rather than the slow STM32/MAX17048 `CRATE` charging flag.
- **Windows PowerShell 5.1**: Chain commands with `;` (and check `$LASTEXITCODE`), never `&&` or `||`.
- **Pre-existing `build/` images**: When updating `VERSION`, rebuild all 5 apps (`rg_tool.py build-img`) so `esp_app_desc_t` matches across every partition.
