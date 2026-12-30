# Building Astro-Go

Astro-Go uses **ESP-IDF v5.3** (target `esp32s3` for the **Astro-Go V2.1.0** PCB) and [`rg_tool.py`](rg_tool.py) to coordinate multi-app builds, full `.img` packing, and NVS serial programming.

> For a simple graphical workflow on Windows, Linux, and macOS, see the [astro-go flasher User Guide](docs/ASTRO_FLASHER_GUIDE.md).

---

## 1. Prerequisites

- **[ESP-IDF v5.3](https://docs.espressif.com/projects/esp-idf/en/release-v5.3/esp32s3/get-started/index.html)**
- **Python 3.10+**
- *(Optional, for GUI flasher)* `pip install -r requirements-studio.txt`

Managed components (`esp_tinyusb` / `tinyusb`) are pinned in `launcher/dependencies.lock` and downloaded automatically by ESP-IDF on the first build.

---

## 2. Activate ESP-IDF

### Linux / macOS
```bash
. ~/esp/v5.3/esp-idf/export.sh
```

### Windows (PowerShell)
```powershell
$env:IDF_TOOLS_PATH = "C:\Espressif"
. "C:\esp\v5.3\esp-idf\export.ps1"
```

---

## 3. Common Commands (`rg_tool.py`)

Use `python3` on Linux/macOS and `python` on Windows.

| Action | Command |
| :--- | :--- |
| Build all 5 apps | `python3 rg_tool.py --target astro-go build` |
| Build + pack complete `.img` | `python3 rg_tool.py --target astro-go build-img` |
| Build + full virgin install | `python3 rg_tool.py --target astro-go --port /dev/ttyACM0 install --serial RGC001` |
| Flash `launcher` only | `python3 rg_tool.py --target astro-go --port /dev/ttyACM0 flash launcher` |
| Write NVS PCB serial only | `python3 rg_tool.py --target astro-go --port /dev/ttyACM0 --serial RGC001 set-serial` |
| Serial monitor | `python3 rg_tool.py --target astro-go --port /dev/ttyACM0 monitor launcher` |
| Clean release build (`.img`) | `python3 rg_tool.py --target astro-go release` |

> On **macOS**, replace `/dev/ttyACM0` with `/dev/cu.usbmodem*`. On **Windows**, use your `COMx` port.

### Applications
- `launcher`: Astro-Go Cosmic UI, BLE Companion v2.1, USB MSC, boot animation (`1280 KB`)
- `retro-core`: NES, SNES, GB, GBC, Game & Watch, SMS/GG/COL, PCE, Lynx (`1280 KB`)
- `prboom-go`: DOOM (`1024 KB`)
- `gwenesis`: Sega Mega Drive / Genesis (`1280 KB`)
- `fmsx`: MSX / MSX2 (`896 KB`)

---

## 4. Direct Flash with `esptool`

```bash
esptool.py --chip esp32s3 -p /dev/ttyACM0 -b 460800 write_flash --flash_size detect 0x0 astro-go_1.2.0_astro-go.img
```

---

## 5. Regenerating Assets (Optional)

```bash
python3 tools/build_boot_assets.py              # Boot sprites + chiptune audio + previews
python3 tools/build_boot_assets.py --keep-audio # Keep custom assets/boot_anim/audio/boot.wav
python3 tools/build_console_logos.py            # Console logos
python3 tools/build_astro_font.py               # Astro 8-bit font
python3 tools/build_ui_assets.py                # UI icons & buttons
python3 tools/build_hourglass.py                # Hourglass bitmap
```

---

## 6. Docker Build

```bash
docker build -t astro-go:latest .
docker run --rm -v "$(pwd)/out:/out" astro-go:latest sh -c "cp /app/astro-go_*.img /out/"
```

---

## 7. Related Guides

- [docs/ASTRO_FLASHER_GUIDE.md](docs/ASTRO_FLASHER_GUIDE.md) — **astro-go flasher** GUI guide
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) — full technical architecture
- [docs/ASTRO_MOBILE_PROTOCOL.md](docs/ASTRO_MOBILE_PROTOCOL.md) — BLE Companion v2.1 protocol
- [PORTING.md](PORTING.md) — porting to new ESP32 hardware
- [THEMING.md](THEMING.md) — custom UI themes
- [LOCALIZATION.md](LOCALIZATION.md) — translations
