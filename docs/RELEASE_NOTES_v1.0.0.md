<p align="center">
  <img src="https://raw.githubusercontent.com/Zoliex/astro-go/v1.0.0/assets/astro-go-logo.png" alt="Astro-Go" width="420" />
</p>

## Quick Installation

### Option 1 — astro-go flasher (Recommended — Windows, Linux & macOS GUI)

```bash
pip install -r requirements-studio.txt
# Windows: launch_astro_studio.bat
# Linux / macOS: ./launch_astro_studio.sh
```

See the full guide: [`docs/ASTRO_FLASHER_GUIDE.md`](https://github.com/Zoliex/astro-go/blob/v1.0.0/docs/ASTRO_FLASHER_GUIDE.md).

### Option 2 — Flash the Prebuilt Image (`esptool` or Browser)

Download **`astro-go_1.0.0_astro-go.img`** and `SHA256SUMS.txt` from the assets below, connect your console over USB-C, and flash at offset **`0x0`**:

- **Command line (`esptool`)**:
  ```bash
  esptool.py --chip esp32s3 write_flash --flash_size detect 0x0 astro-go_1.0.0_astro-go.img
  ```
- **Browser (no install)**: open [esptool-js](https://espressif.github.io/esptool-js/), select `astro-go_1.0.0_astro-go.img` at offset **`0x0`**, and click **Program**.

*(Optional)* Program your unit PCB serial number into NVS:
```bash
python3 rg_tool.py --target astro-go --port <PORT> --serial RGC001 set-serial
```

### Verify SHA-256 Checksum

```bash
# Linux / macOS
sha256sum -c SHA256SUMS.txt

# Windows (PowerShell)
Get-FileHash .\astro-go_1.0.0_astro-go.img -Algorithm SHA256
```

---

## Highlights in `v1.0.0`

### Hardware — Astro-Go V2.1.0 (`ESP32-S3-WROOM-1-N16R8`)
- Dedicated `astro-go` target on **ESP-IDF v5.3** (`ST7789T3` `320×240` SPI Mode 3, microSD `SPI2_HOST`, `PCM5102A` I2S DAC → `PAM8406`, GPIO + ADC1 inputs, shared I2C0 @ `100 kHz`).
- Expanded **16 MB** Flash partition table (`5.69 MB` used):
  - `launcher` (`0x010000`, `1280 KB`)
  - `retro-core` (`0x150000`, `1280 KB`) — NES, SNES, GB, GBC, Game & Watch, SMS/GG/COL, PCE, Lynx
  - `prboom-go` (`0x290000`, `1024 KB`) — DOOM
  - `gwenesis` (`0x390000`, `1280 KB`) — Mega Drive / Genesis
  - `fmsx` (`0x4D0000`, `896 KB`) — MSX / MSX2
- Preventive `adc_ll_rtc_reset()` on boot fixes RTC SAR ADC watchdog loops after mid-conversion USB/SW resets.
- Tamper-proof composite serial number `<NVS_ID>-<EFUSE_MAC_HEX>` exposed in serial logs, *About*, USB MSC, and BLE `STATUS`.

### Astro-Go Cosmic UI & Boot Animation
- Custom proportional **Astro 8-bit** font and 4 themes (`Astro Mars`, `Deep Space`, `Solar Flare`, `Classic`).
- Frameless home wheel with authentic console logos, dimmed/locked empty consoles, and settings to hide empty consoles on home and/or in lists.
- Fast game list with search bar and priority cover art previews.
- Interactive 8-bit Mars boot animation (launchpad, waving alien, rocket liftoff, Moon explosion, 1980s `ASTROGO` logo, loading spinner) with cold-boot backlight fade-in and `/sd/retro-go/boot/` overrides.
- Native PNG screenshots in **both launcher and emulators** (`MENU → Debug → Save screenshot`, saved to `/sd/screenshots/shot_0001.png`).

### Battery, USB MSC, Audio & Haptics
- `STM32F103` (`0x42`) ↔ `MAX17048` (`0x36`) I2C bridge with **CRC-8/SMBus** validation.
- **Instant USB-driven charging detection** (`250 ms` unplug timeout, zero `CRATE` lag).
- Vertically centered battery icon & `%` readout, **gold lightning bolt on emerald fill** while charging, and **in-game battery OSD** (plug-in toast, low `<= 10%` / `0x04` / `0x20`, critical `<= 5%` / `0x08`, clean shutdown `0x10`) + haptic alerts.
- **DRV2605L** closed-loop coin ERM driver (`TS2200 Library C`) with automatic **`{0x5A, 0x5B}`** I2C address detection and auto-recovery.
- **USB Drive Mode (TinyUSB MSC)** with real-time progress bar and dynamic serial descriptor.
- `36 dB` logarithmic audio volume curve, configurable headroom cap (`RG_AUDIO_MAX_VOLUME = 10%`), and bottom-right volume OSD.

### BLE Companion v2.1 & Config Sync
- NimBLE Bluetooth active from boot and inside menus/dialogs (Wi-Fi hidden to preserve Flash/RAM).
- Full v2.1 RPC set: `include_empty`, `get_settings`/`set_settings`, `export_config`, `mv`, `favorites`/`favorite_set`, `launch`, `input`, `power`, and windowed `get_stream`/`get_ack`.
- Bidirectional sync with `/sd/retro-go/config/settings.json`.

---

## Documentation
- [README](https://github.com/Zoliex/astro-go/blob/v1.0.0/README.md)
- [astro-go flasher Guide](https://github.com/Zoliex/astro-go/blob/v1.0.0/docs/ASTRO_FLASHER_GUIDE.md)
- [Technical Architecture](https://github.com/Zoliex/astro-go/blob/v1.0.0/docs/ARCHITECTURE.md)
- [BLE Companion v2.1 Protocol](https://github.com/Zoliex/astro-go/blob/v1.0.0/docs/ASTRO_MOBILE_PROTOCOL.md)
- [STM32 I2C Protocol](https://github.com/Zoliex/astro-go/blob/v1.0.0/components/retro-go/targets/astro-go/docs/STM32_I2C_PROTOCOL.md)
- [Boot Animation Guide](https://github.com/Zoliex/astro-go/blob/v1.0.0/components/retro-go/targets/astro-go/docs/BOOT_ANIMATION.md)
