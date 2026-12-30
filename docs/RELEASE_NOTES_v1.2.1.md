<p align="center">
  <img src="https://raw.githubusercontent.com/Zoliex/astro-go/v1.2.1/assets/astro-go-logo.png" alt="Astro-Go" width="420" />
</p>

## Quick Installation

### Option 1 — astro-go flasher (Recommended — Windows, Linux & macOS GUI)

```bash
pip install -r requirements-studio.txt
# Windows: launch_astro_studio.bat
# Linux / macOS: ./launch_astro_studio.sh
```

See the full guide: [`docs/ASTRO_FLASHER_GUIDE.md`](https://github.com/Zoliex/astro-go/blob/v1.2.1/docs/ASTRO_FLASHER_GUIDE.md).

### Option 2 — Flash the Prebuilt Image (`esptool` or Browser)

Download **`astro-go_1.2.1_astro-go.img`** and `SHA256SUMS.txt` from the assets below, connect your console over USB-C, and flash at offset **`0x0`**:

- **Command line (`esptool`)**:
  ```bash
  esptool.py --chip esp32s3 write_flash --flash_size detect 0x0 astro-go_1.2.1_astro-go.img
  ```
- **Browser (no install)**: open [esptool-js](https://espressif.github.io/esptool-js/), select `astro-go_1.2.1_astro-go.img` at offset **`0x0`**, and click **Program**.

*(Optional)* Program your unit PCB serial number and initial language into NVS:
```bash
python3 rg_tool.py --target astro-go --port <PORT> --serial RGC001 --lang en set-serial
# Or update only the initial language (preserves serial number):
python3 rg_tool.py --target astro-go --port <PORT> --lang fr set-lang
```

### Verify SHA-256 Checksum

```bash
# Linux / macOS
sha256sum -c SHA256SUMS.txt

# Windows (PowerShell)
Get-FileHash .\astro-go_1.2.1_astro-go.img -Algorithm SHA256
```

---

## What's New in `v1.2.1`

- **Localized Home Wheel Tabs & Fixed Scaling**:
  - Replaced static French bitmaps for `all`, `favorite`, `recent`, and `settings` with dynamic localized wordmarks rendered directly from `components/retro-go/translations.h` (`All games` / `Tous les jeux` / `Alle Spiele`, `Favorites` / `Favoris` / `Favoriten`, `Recent` / `Récents` / `Zuletzt`, `Settings` / `Paramètres` / `Einstellungen`).
  - **Fixed vertical stretching**: removed `RG_TEXT_BIGGER` (which only scales glyphs vertically in Retro-Go's `get_glyph()`) and used uniform 1:1 square-pixel scaling (`3×` centered on the Home Wheel, `2×` left-aligned in the List Header) so text looks crisp and properly proportioned in all languages.
- **Full Launcher & Boot Animation Localization (EN / FR / DE)**:
  - Centralized all remaining launcher UI, search bar, virtual keyboard, footer hint, and boot animation strings (`Press A` / `Appuyez sur A` / `Drücke A`, `Starting` / `Démarrage` / `Starten`) in `components/retro-go/translations.h`.
  - Added UTF-8 Latin-1 decoding and German diacritics (`ä`, `ö`, `ü`) to the boot animation 5×7 font (`boot_anim.c`).

---

## Full Highlights (`v1.0.0` → `v1.2.1`)

### Tooling & Provisioning
- **100% English `astro-go flasher`** (`astro_studio.py`) for Windows, Linux, and macOS with dynamic **Firmware language** selector (`Keep current`, `English`, `Français`, `Deutsch`).
- Safe NVS read-and-merge (`--lang`, `set-lang`) in `rg_tool.py` preserving `astro/serial` and `astro/lang`.
- Tamper-proof composite serial number `<NVS_ID>-<EFUSE_MAC_HEX>` and **NVS Language** readout in **Board Config**.

### Hardware — Astro-Go V2.1.0 (`ESP32-S3-WROOM-1-N16R8`)
- Dedicated `astro-go` target on **ESP-IDF v5.3** (`ST7789T3` `320×240` SPI Mode 3, microSD `SPI2_HOST`, `PCM5102A` I2S DAC → `PAM8406`, GPIO + ADC1 inputs, shared I2C0 @ `100 kHz`).
- Expanded **16 MB** Flash partition table (`5.69 MB` used): `launcher` (`1280 KB`), `retro-core` (`1280 KB`), `prboom-go` (`1024 KB`), `gwenesis` (`1280 KB`), `fmsx` (`896 KB`).

### UI, Screenshots, Battery, Audio, Haptics & BLE v2.1
- Astro 8-bit font, 4 themes, frameless home wheel, fast game list with search bar, and fast `L + R` Options menu with separated **`Take screenshot`** (`/sd/screenshots/shot_0001.png`).
- Interactive 8-bit Mars boot animation with `/sd/retro-go/boot/` overrides.
- `STM32F103` (`0x42`) ↔ `MAX17048` (`0x36`) I2C bridge with CRC-8/SMBus validation, instant USB-driven charging bolt, and in-game battery OSD + haptic alerts.
- `DRV2605L` closed-loop ERM driver (`{0x5A, 0x5B}` auto-detect), TinyUSB MSC drive mode, `36 dB` log audio curve, and NimBLE **BLE Companion v2.1** + `settings.json` sync.

---

## Documentation
- [README](https://github.com/Zoliex/astro-go/blob/v1.2.1/README.md)
- [astro-go flasher Guide](https://github.com/Zoliex/astro-go/blob/v1.2.1/docs/ASTRO_FLASHER_GUIDE.md)
- [Technical Architecture](https://github.com/Zoliex/astro-go/blob/v1.2.1/docs/ARCHITECTURE.md)
- [BLE Companion v2.1 Protocol](https://github.com/Zoliex/astro-go/blob/v1.2.1/docs/ASTRO_MOBILE_PROTOCOL.md)
- [STM32 I2C Protocol](https://github.com/Zoliex/astro-go/blob/v1.2.1/components/retro-go/targets/astro-go/docs/STM32_I2C_PROTOCOL.md)
- [Boot Animation Guide](https://github.com/Zoliex/astro-go/blob/v1.2.1/components/retro-go/targets/astro-go/docs/BOOT_ANIMATION.md)
