<p align="center">
  <img src="assets/astro-go-logo.png" alt="Astro-Go Logo" width="460" />
</p>

<p align="center">
  <strong>Portable ESP32-S3 retro gaming console firmware (based on Retro-Go) — 8-bit cosmic UI, PCM5102A audio, DRV2605L haptics, USB MSC drive mode, BLE Companion v2.1, and a cross-platform GUI flasher.</strong>
</p>

<p align="center">
  <a href="https://github.com/Zoliex/astro-go/releases/tag/v1.1.0"><img src="https://img.shields.io/badge/release-v1.1.0-f47024?style=for-the-badge" alt="Release v1.1.0" /></a>
  <img src="https://img.shields.io/badge/MCU-ESP32--S3--N16R8-48c4f8?style=for-the-badge" alt="ESP32-S3-N16R8" />
  <img src="https://img.shields.io/badge/ESP--IDF-v5.3-e7352c?style=for-the-badge" alt="ESP-IDF v5.3" />
  <img src="https://img.shields.io/badge/OS-Windows%20%7C%20Linux%20%7C%20macOS-2ea043?style=for-the-badge" alt="Windows Linux macOS" />
  <a href="COPYING"><img src="https://img.shields.io/badge/license-GPLv2-blue?style=for-the-badge" alt="GPLv2" /></a>
</p>

<p align="center">
  <a href="#quick-installation">Installation</a> •
  <a href="#preview">Preview</a> •
  <a href="#features">Features</a> •
  <a href="#hardware-astro-go-v210">Hardware</a> •
  <a href="#sd-card-layout">SD Card</a> •
  <a href="#capturing-screenshots">Screenshots</a> •
  <a href="#documentation">Documentation</a> •
  <a href="#license">License</a>
</p>

---

## Quick Installation

### Option 1 — Astro-Go Flasher (Recommended — Windows, Linux & macOS GUI)

[**astro-go flasher**](docs/ASTRO_FLASHER_GUIDE.md) (`astro_studio.py`) is a cross-platform PySide6 GUI that walks you through 3 simple steps: select & inspect the board, choose firmware partitions, and flash (or perform a full virgin install with your unit serial number).

```bash
pip install -r requirements-studio.txt
```

- **Windows**: double-click [`launch_astro_studio.bat`](launch_astro_studio.bat)
- **Linux / macOS**: `./launch_astro_studio.sh` (or `python3 astro_studio.py`)

> On **Linux**, grant serial port access if needed: `sudo usermod -aG dialout "$USER"` (Debian/Ubuntu) or `sudo usermod -aG uucp "$USER"` (Arch/Fedora), then log out and back in.
> On **macOS**, select **`/dev/cu.usbmodem*`** (the flasher hides matching `/dev/tty.*` entries automatically).

### Option 2 — Flash the Prebuilt Image (`esptool` or Browser)

1. Download **`astro-go_1.1.0_astro-go.img`** and `SHA256SUMS.txt` from the [Releases page](https://github.com/Zoliex/astro-go/releases).
2. Connect your **Astro-Go** console over USB-C.
3. Flash the complete image at offset **`0x0`**:
   - **Command line (`esptool`)** — Windows, Linux, and macOS:
     ```bash
     esptool.py --chip esp32s3 write_flash --flash_size detect 0x0 astro-go_1.1.0_astro-go.img
     ```
   - **Web browser (no install)**: open [esptool-js](https://espressif.github.io/esptool-js/) in Chrome/Edge, connect the serial port, select `astro-go_1.1.0_astro-go.img` at offset **`0x0`**, and click **Program**.
4. *(Optional)* Program your unit PCB serial number into NVS without reflashing apps:
   ```bash
   python3 rg_tool.py --target astro-go --port /dev/ttyACM0 --serial RGC001 set-serial
   ```

### Option 3 — Build from Source (CLI)

Requires **ESP-IDF v5.3**. See [BUILDING.md](BUILDING.md) for full details.

```bash
# Linux / macOS
. ~/esp/v5.3/esp-idf/export.sh
python3 rg_tool.py --target astro-go build-img
python3 rg_tool.py --target astro-go --port /dev/ttyACM0 install --serial RGC001
```

```powershell
# Windows (PowerShell)
$env:IDF_TOOLS_PATH = "C:\Espressif"
. "C:\esp\v5.3\esp-idf\export.ps1"
python rg_tool.py --target astro-go build-img
python rg_tool.py --target astro-go --port COM8 install --serial RGC001
```

---

## Preview

| Cosmic Home Wheel | Game List, Search & Box Art |
| :---: | :---: |
| ![Astro-Go Home Wheel](assets/screenshots/home_wheel.png) | ![Astro-Go Game List](assets/screenshots/game_list.png) |

| In-Game (Sega Mega Drive) | Boot Animation — Liftoff |
| :---: | :---: |
| ![Astro-Go In-Game](assets/screenshots/ingame_sonic.png) | ![Astro-Go Boot Liftoff](assets/screenshots/boot_liftoff.png) |

<p align="center">
  <img src="assets/ui/preview_flasher.png" alt="astro-go flasher cross-platform GUI" width="720" />
</p>

---

## Features

### Supported Systems

| Partition | Included Emulators | OTA Size |
| :--- | :--- | ---: |
| `launcher` | **Astro-Go Cosmic** UI, BLE Companion v2.1, USB MSC drive mode, boot animation | `1280 KB` |
| `retro-core` | **NES**, **SNES**, **Game Boy**, **Game Boy Color**, **Game & Watch**, **SMS / Game Gear / ColecoVision**, **PC Engine**, **Atari Lynx** | `1280 KB` |
| `prboom-go` | **DOOM** (PrBoom 2.5.0, WAD mods) | `1024 KB` |
| `gwenesis` | **Sega Mega Drive / Genesis** | `1280 KB` |
| `fmsx` | **MSX / MSX2** (fMSX) | `896 KB` |

### Astro-Go Enhancements

- **Astro-Go Cosmic UI**: custom proportional **Astro 8-bit** pixel font, frameless home wheel with authentic console logos (dimmed/locked when empty), smooth game list with quick search bar, 4 built-in themes (`Astro Mars`, `Deep Space`, `Solar Flare`, `Classic`), and toggles to hide empty consoles on the home screen and/or in lists.
- **8-bit Boot Animation**: cold-boot backlight fade-in, interactive Mars launchpad scene (*Press A*), rocket flight to the Moon, explosion, 1980s `ASTROGO / powered by retro-go` logo, and `Loading` spinner — customizable via Python matrices or `/sd/retro-go/boot/` — see [BOOT_ANIMATION.md](components/retro-go/targets/astro-go/docs/BOOT_ANIMATION.md).
- **USB Drive Mode (TinyUSB MSC)**: instant USB data cable detection, compact popup with fast real-time progress bar (`Do not unplug`), and dynamic USB serial descriptor (`<NVS_ID>-<ESP_SN>`).
- **BLE Companion v2.1 (NimBLE)**: active from boot and inside every menu/dialog (Wi-Fi hidden to preserve Flash/RAM). Lets a companion Android app read status, sync/export `settings.json`, manage ROMs (`ls`, `mkdir`, `rm`, `mv`, uploads, and windowed `get_stream` downloads), toggle favorites, launch games, and send virtual `input` / `power` commands — see [ASTRO_MOBILE_PROTOCOL.md](docs/ASTRO_MOBILE_PROTOCOL.md).
- **Calibrated I2S Audio**: external `PCM5102A` DAC → `PAM8406` amp with a `36 dB` perceptual logarithmic curve, configurable headroom cap (`RG_AUDIO_MAX_VOLUME = 10%`), and bottom-right volume OSD.
- **DRV2605L Haptics**: closed-loop coin ERM profile (`TS2200 Library C`) for button clicks, boot animation, battery alerts, and in-game rumble — with **automatic `{0x5A, 0x5B}` I2C address detection** and self-recovery from standby/reset.
- **Dual-MCU Battery Management (`STM32F103` + `MAX17048`)**: CRC-8/SMBus-validated I2C frames, optional `%` readout vertically centered with the battery icon, **instant USB-driven charging bolt**, **in-game battery OSD** (plug-in toast, low `<= 10%` / critical `<= 5%` blink + haptic alerts), and safe shutdown on `FLAG_SHUTDOWN_PENDING` — see [STM32_I2C_PROTOCOL.md](components/retro-go/targets/astro-go/docs/STM32_I2C_PROTOCOL.md).
- **Synchronized SD Config**: all settings (except `boot`) sync bidirectionally to `/sd/retro-go/config/settings.json`.
- **Tamper-Proof Composite Serial Number**: `<NVS_ID>-<EFUSE_MAC_HEX>` (e.g. `RGC001-7CE8B1B970C8`), combining a unit PCB ID stored in NVS with the factory-fused silicon MAC.
- **Real PNG Screenshots**: fast screenshot capture in both the launcher and emulators (`L + R` or `START + SELECT` → `Take screenshot` at the bottom, also in `Debug menu → Save screenshot`) saving incrementing files to `/sd/screenshots/shot_0001.png`.
- **ESP32-S3 Stability**: preventive `adc_ll_rtc_reset()` before the first ADC conversion eliminates RTC SAR ADC watchdog loops after mid-conversion USB/SW resets.

---

## Hardware (Astro-Go V2.1.0)

| Subsystem | Part / Reference | ESP32-S3 Pinout / Bus |
| :--- | :--- | :--- |
| **Main MCU** | `ESP32-S3-WROOM-1-N16R8` (16 MB Flash, 8 MB PSRAM) | Native USB `IO19/IO20` (USB-Serial/JTAG & TinyUSB MSC) |
| **Display** | `ST7789T3` 2.8" `320×240` (`CS` tied to GND, SPI Mode 3) | `SPI3_HOST` — `MOSI=12`, `CLK=48`, `DC=47`, `RST=3`, `BL=39` |
| **MicroSD** | Push-Pull TF slot (FAT32, 10 kΩ pull-ups) | `SPI2_HOST` — `CS=10`, `MOSI=11`, `CLK=13`, `MISO=14` |
| **Audio** | `PCM5102A` I2S DAC → jack + `PAM8406` Class-D amp | `I2S` — `BCK=41`, `WS=42`, `DATA=40` |
| **Shared I2C Bus** | `STM32F103C8T6` (`0x42`) + `DRV2605LDGSR` (`0x5A`/`0x5B`) | `SDA=8`, `SCL=9` @ `100 kHz` (2.2 kΩ pull-ups) |
| **Digital Buttons** | A, B, X, Y, L, R, Vol+, Vol− (active LOW) | `A=18`, `B=21`, `X=15`, `Y=5`, `L=16`, `R=17`, `V+=2`, `V-=1` |
| **Analog Buttons** | Resistor ladder (D-Pad, Start, Select, Menu) | `ADC1_CH6=IO7` (U/D), `CH5=IO6` (L/R), `CH3=IO4` (ST/SEL/MENU) |
| **Power & Gauge** | `IP2312` + `MAX17048` (`0x36`) via `STM32F103C8T6` | I2C bridge `0x42`, `KEEP_ON` / `BTN_PWR` on STM32 |

### 16 MB Flash Partition Table (`5.69 MB` used)

| Partition | Type | Offset | Size |
| :--- | :--- | :--- | ---: |
| `nvs` | `data/nvs` | `0x009000` | `16 KB` |
| `otadata` | `data/ota` | `0x00D000` | `8 KB` |
| `phy_init` | `data/phy` | `0x00F000` | `4 KB` |
| `launcher` | `app/ota_0` | `0x010000` | `1280 KB` |
| `retro-core` | `app/ota_1` | `0x150000` | `1280 KB` |
| `prboom-go` | `app/ota_2` | `0x290000` | `1024 KB` |
| `gwenesis` | `app/ota_3` | `0x390000` | `1280 KB` |
| `fmsx` | `app/ota_4` | `0x4D0000` | `896 KB` |

---

## SD Card Layout

Format your microSD card as **FAT32** using this directory layout:

```text
/sd/
├── roms/
│   ├── nes/          # NES (.nes, .zip)
│   ├── snes/         # SNES (.sfc, .smc)
│   ├── gb/           # Game Boy (.gb)
│   ├── gbc/          # Game Boy Color (.gbc)
│   ├── gw/           # Game & Watch (.gw, packed with LCD-Game-Shrinker)
│   ├── sms/          # Master System (.sms)
│   ├── gg/           # Game Gear (.gg)
│   ├── md/           # Mega Drive / Genesis (.md, .bin)
│   ├── col/          # ColecoVision (.col)
│   ├── pce/          # PC Engine (.pce)
│   ├── lnx/          # Atari Lynx (.lnx)
│   ├── doom/         # DOOM (.wad)
│   └── msx/          # MSX (.rom, .mx1, .mx2)
├── romart/           # PNG cover art (160×168), filename or CRC32 based
├── screenshots/      # Console PNG captures (shot_0001.png, ...)
└── retro-go/
    ├── bios/         # gb_bios.bin, gbc_bios.bin, fds_bios.bin, msx/...
    ├── boot/         # (Optional) custom PNG sprite grids & boot.wav
    └── config/
        └── settings.json   # Synchronized global configuration
```

---

## Capturing Screenshots

### 1. Real Screenshots Directly on the Console (`320×240` PNG)
Both the **launcher** and **emulators** support fast native PNG screenshot capture to the SD card:
1. Press **`L + R`** (or **`START + SELECT`**) to open the menu (**Options** in the launcher, game menu in emulators).
2. Select **`Take screenshot`** at the very bottom and press **`A`** (tip: press **`Up`** to wrap straight to it, then **`A`**; it is also available in **Options → Take screenshot** in-game and **Debug menu → Save screenshot**).
3. The console saves an incrementing PNG file to **`/sd/screenshots/shot_0001.png`** (`shot_0002.png`, etc.), displays a confirmation alert with the exact path, and returns directly to the launcher or game.
4. Plug the console in over USB-C to open **USB Drive Mode** (or pull via **BLE Companion**) and copy the PNG files from `/sd/screenshots/`.

### 2. Regenerating Asset & Boot Previews on PC
```bash
# Regenerate boot animation sprite sheet & 2×2 scenes preview
python3 tools/build_boot_assets.py --from-sprites --keep-audio

# Regenerate console logos, Astro 8-bit font, UI icons & hourglass previews
python3 tools/build_console_logos.py
python3 tools/build_astro_font.py
python3 tools/build_ui_assets.py
python3 tools/build_hourglass.py
```

---

## Documentation

| Document | Description |
| :--- | :--- |
| [**docs/ASTRO_FLASHER_GUIDE.md**](docs/ASTRO_FLASHER_GUIDE.md) | Complete Windows / Linux / macOS guide for **astro-go flasher** |
| [**docs/ARCHITECTURE.md**](docs/ARCHITECTURE.md) | Dual-MCU architecture, I2C/USB/BLE data flows, and design decisions |
| [**docs/ASTRO_MOBILE_PROTOCOL.md**](docs/ASTRO_MOBILE_PROTOCOL.md) | Full **BLE Companion v2.1** GATT & JSON-RPC specification |
| [**STM32_I2C_PROTOCOL.md**](components/retro-go/targets/astro-go/docs/STM32_I2C_PROTOCOL.md) | `STM32F103` (`0x42`) ↔ `ESP32-S3` I2C register map & CRC-8/SMBus |
| [**BOOT_ANIMATION.md**](components/retro-go/targets/astro-go/docs/BOOT_ANIMATION.md) | Customizing 8-bit boot sprites and chiptune audio |
| [**BUILDING.md**](BUILDING.md) | Cross-platform CLI build guide (`rg_tool.py` & ESP-IDF v5.3) |
| [**CHANGELOG.md**](CHANGELOG.md) | Complete changelog |
| [**docs/RELEASE_NOTES_v1.1.0.md**](docs/RELEASE_NOTES_v1.1.0.md) | Release notes for `v1.1.0` |

---

## Acknowledgements

**Astro-Go** is a customized fork of [**Retro-Go**](https://github.com/ducalex/retro-go) by `ducalex` and contributors. Thanks to the authors of the integrated cores and libraries: `Go-Play`, `HuExpress`, `libretro-handy`, `Snes9x 2005`, `PrBoom 2.5.0`, `Gwenesis` (`bzhxx`), `lcd-game-emulator` (`bzhxx`), `fMSX` (Marat Fayzullin), and `lodepng`.

## License

Licensed under **[GPLv2](COPYING)**, except for third-party components under their own licenses (`fmsx`, `handy-go`).
