<p align="center">
  <img src="https://raw.githubusercontent.com/Zoliex/astro-go/v1.2.0/assets/astro-go-logo.png" alt="Astro-Go" width="420" />
</p>

## Quick Installation

### Option 1 — astro-go flasher (Recommended — Windows, Linux & macOS GUI)

```bash
pip install -r requirements-studio.txt
# Windows: launch_astro_studio.bat
# Linux / macOS: ./launch_astro_studio.sh
```

See the full guide: [`docs/ASTRO_FLASHER_GUIDE.md`](https://github.com/Zoliex/astro-go/blob/v1.2.0/docs/ASTRO_FLASHER_GUIDE.md).

### Option 2 — Flash the Prebuilt Image (`esptool` or Browser)

Download **`astro-go_1.2.0_astro-go.img`** and `SHA256SUMS.txt` from the assets below, connect your console over USB-C, and flash at offset **`0x0`**:

- **Command line (`esptool`)**:
  ```bash
  esptool.py --chip esp32s3 write_flash --flash_size detect 0x0 astro-go_1.2.0_astro-go.img
  ```
- **Browser (no install)**: open [esptool-js](https://espressif.github.io/esptool-js/), select `astro-go_1.2.0_astro-go.img` at offset **`0x0`**, and click **Program**.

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
Get-FileHash .\astro-go_1.2.0_astro-go.img -Algorithm SHA256
```

---

## What's New in `v1.2.0`

- **English-Only `astro-go flasher` (`astro_studio.py`)**:
  - Translated the entire PySide6 GUI to English (titles, steps, buttons, tooltips, dialogs, `KB`/`MB` formatting, logs, and Linux serial hints).
  - Refreshed `assets/ui/preview_flasher.png` and updated `docs/ASTRO_FLASHER_GUIDE.md`.
- **Firmware Language Provisioning**:
  - Added a **`Firmware language`** selector in Step 2 of `astro-go flasher` that dynamically reads all compiled languages from `rg_localization.h` and `translations.h` (`English (en)`, `Français (fr)`, `Deutsch (de)`).
  - Added `--lang` and `set-lang` support in `rg_tool.py` with safe NVS read-and-merge so setting the language never erases `astro/serial` (and vice versa).
  - Firmware (`rg_system.c`, `rg_gui.c`) applies `astro/lang` + `astro/lang_pending=1` on the next boot, syncs it to `/sd/retro-go/config/settings.json` once the SD card is mounted, clears `lang_pending`, and remains changeable anytime on the console (**Settings → System & Advanced → Language**).
  - Added **`NVS Language`** readout to **Board Config** in `astro-go flasher`.

---

## Full Highlights (`v1.0.0` → `v1.2.0`)

### Hardware — Astro-Go V2.1.0 (`ESP32-S3-WROOM-1-N16R8`)
- Dedicated `astro-go` target on **ESP-IDF v5.3** (`ST7789T3` `320×240` SPI Mode 3, microSD `SPI2_HOST`, `PCM5102A` I2S DAC → `PAM8406`, GPIO + ADC1 inputs, shared I2C0 @ `100 kHz`).
- Expanded **16 MB** Flash partition table (`5.69 MB` used): `launcher` (`1280 KB`), `retro-core` (`1280 KB`), `prboom-go` (`1024 KB`), `gwenesis` (`1280 KB`), `fmsx` (`896 KB`).
- Preventive `adc_ll_rtc_reset()` on boot and tamper-proof composite serial number `<NVS_ID>-<EFUSE_MAC_HEX>`.

### Astro-Go Cosmic UI, Screenshots & Boot Animation
- Custom proportional **Astro 8-bit** font, 4 themes (`Astro Mars`, `Deep Space`, `Solar Flare`, `Classic`), frameless home wheel, fast game list with search bar, and priority artwork previews.
- Fast `L + R` (or `START + SELECT`) Options menu in the launcher with separated **`Take screenshot`** at the bottom (and in-game pause menu / Options), saving incrementing `320×240` PNGs to `/sd/screenshots/shot_0001.png`.
- Interactive 8-bit Mars boot animation (launchpad, waving alien, rocket liftoff, Moon explosion, 1980s `ASTROGO` logo, loading spinner) with `/sd/retro-go/boot/` override support.

### Battery, USB MSC, Audio, Haptics & BLE Companion v2.1
- `STM32F103` (`0x42`) ↔ `MAX17048` (`0x36`) I2C bridge with CRC-8/SMBus validation, instant USB-driven charging bolt, and in-game battery OSD + haptic alerts.
- `DRV2605L` closed-loop coin ERM driver with automatic `{0x5A, 0x5B}` I2C address detection and auto-recovery.
- TinyUSB MSC drive mode with real-time progress bar and dynamic serial descriptor.
- `36 dB` logarithmic audio volume curve (`RG_AUDIO_MAX_VOLUME = 10%`) and bottom-right volume OSD.
- NimBLE **BLE Companion v2.1** active from boot and inside menus/dialogs + bidirectional `/sd/retro-go/config/settings.json` sync.

---

## Documentation
- [README](https://github.com/Zoliex/astro-go/blob/v1.2.0/README.md)
- [astro-go flasher Guide](https://github.com/Zoliex/astro-go/blob/v1.2.0/docs/ASTRO_FLASHER_GUIDE.md)
- [Technical Architecture](https://github.com/Zoliex/astro-go/blob/v1.2.0/docs/ARCHITECTURE.md)
- [BLE Companion v2.1 Protocol](https://github.com/Zoliex/astro-go/blob/v1.2.0/docs/ASTRO_MOBILE_PROTOCOL.md)
- [STM32 I2C Protocol](https://github.com/Zoliex/astro-go/blob/v1.2.0/components/retro-go/targets/astro-go/docs/STM32_I2C_PROTOCOL.md)
- [Boot Animation Guide](https://github.com/Zoliex/astro-go/blob/v1.2.0/components/retro-go/targets/astro-go/docs/BOOT_ANIMATION.md)
