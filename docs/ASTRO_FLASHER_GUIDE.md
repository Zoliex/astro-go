# astro-go flasher User Guide (`astro_studio.py`)

**astro-go flasher** is a cross-platform PySide6 GUI (**Windows**, **Linux**, **macOS**) to inspect an **Astro-Go** console, program its unit PCB serial number (`NVS`), visualize Flash usage, and build/flash any combination of firmware partitions.

<p align="center">
  <img src="../assets/ui/preview_flasher.png" alt="astro-go flasher preview" width="760" />
</p>

---

## 1. Prerequisites

1. **Python 3.10+** (tested up to Python 3.14)
2. **ESP-IDF v5.3** installed locally
3. Python GUI dependencies:
   ```bash
   pip install -r requirements-studio.txt
   ```
   *(Installs `PySide6>=6.6.0` and `pyserial>=3.5`.)*

### Auto-Detected ESP-IDF Paths

| OS | Default `IDF_PATH` (if env unset) | Default `IDF_TOOLS_PATH` | Export Script |
| :--- | :--- | :--- | :--- |
| **Windows** | `C:\esp\v5.3\esp-idf` | `C:\Espressif` | `export.ps1` (PowerShell) |
| **Linux** | `~/esp/v5.3/esp-idf`, `~/esp/esp-idf`, or `/opt/esp-idf` | `~/.espressif` | `export.sh` (`bash`) |
| **macOS** | `~/esp/v5.3/esp-idf`, `~/esp/esp-idf`, or `/opt/esp-idf` | `~/.espressif` | `export.sh` (`bash`) |

If your ESP-IDF installation lives elsewhere, click **Settings** in the header to set `IDF_PATH` and `IDF_TOOLS_PATH` (saved locally in `astro_studio_config.json`, which is gitignored).

### Serial Permissions by OS

- **Windows**: no extra driver required for native ESP32-S3 (`USB-Serial/JTAG`, `VID:303A`).
- **Linux**: add your user to the serial group, then log out and back in:
  ```bash
  sudo usermod -aG dialout "$USER"   # Debian / Ubuntu / Linux Mint
  sudo usermod -aG uucp "$USER"      # Arch Linux / Fedora / Manjaro
  ```
- **macOS**: select **`/dev/cu.usbmodem*`**. Duplicate `/dev/tty.*` entries are hidden automatically to prevent `esptool` DCD blocking.

---

## 2. Launching

- **Windows**: double-click **`launch_astro_studio.bat`** (auto-detects `pyw -3`, `pythonw`, `py -3`, or `python`).
- **Linux / macOS**:
  ```bash
  chmod +x launch_astro_studio.sh   # first time only
  ./launch_astro_studio.sh
  ```
  *(Automatically uses `.venv/bin/python` if present, otherwise `python3`.)*

---

## 3. Three-Step Workflow

### Step 1 — Select the Board
1. Plug your **Astro-Go** console in over USB-C. Serial ports refresh automatically every `2.5 s`.
2. `ESP32-S3` ports (`VID:303A`) are sorted to the top.
3. Click **Read** to fetch:
   - **MAC address** and factory **ESP eFuse SN** (12 uppercase hex characters, e.g. `7CE8B1B970C8`),
   - **PCB serial number** stored in **NVS** (`astro/serial`, e.g. `RGC001`),
   - Installed **firmware version** and **partition table**.
4. Enter a **PCB SN** (1–31 chars: `A-Z`, `a-z`, `0-9`, `.`, `_`, `-`), or leave empty to keep the current one. The live preview displays the final composite serial:
   ```text
   RGC001-7CE8B1B970C8
   ```

> If the flash is empty, the app automatically switches to **First initialization** mode and selects all 5 firmware partitions.

### Step 2 — Choose Firmware Partitions & Language
- Toggle any subset of `launcher`, `retro-core`, `prboom-go`, `gwenesis`, `fmsx` (quick buttons: **Launcher only** / **All**).
- Pick the **Firmware language** to provision on the board (`Keep current`, or any language compiled into the firmware such as `English (en)`, `Français (fr)`, `Deutsch (de)`). The selected language is written safely to NVS (`astro/lang` + `astro/lang_pending=1`) without erasing the serial number, applied automatically on the next boot, synced to `/sd/retro-go/config/settings.json`, and **can always be changed later directly on the console** under **Settings → System & Advanced → Language**.
- Enable **Rebuild before upload** to compile via `rg_tool.py` before flashing; otherwise existing `<app>/build/<app>.bin` files are flashed directly.

### Step 3 — Upload
- **Upload**: flashes only the selected partitions without touching other partitions or NVS (unless a new PCB SN or Firmware language is selected).
- **Virgin install / First initialization**: builds and flashes the complete image at `0x0` (bootloader + partition table + all 5 apps + optional NVS serial and language).
- **Cancel**: cleanly terminates the running task (`taskkill /F /T` on Windows, `killpg` on Linux/macOS).

---

## 4. Board Config Dialog

Available in the header whenever a board is connected:
- Hardware summary (port, chip, MAC, ESP SN, **NVS language**, firmware version, ESP-IDF version).
- **Segmented Flash usage bar** with per-partition tooltips and legend.
- **Edit PCB SN (NVS)**: writes the NVS partition (`astro/serial`) via `rg_tool.py set-serial` while preserving the stored language.
- **CLI Language Provisioning**: you can also update only the initial firmware language from the command line without touching the serial number:
  ```bash
  python3 rg_tool.py --target astro-go --port <PORT> --lang fr set-lang
  ```
- **Refresh (Read)**: re-reads flash metadata from the board.
- **Restart**: triggers a hardware RTS reset.
- **Erase Flash & SPIFFS**: performs a full `esptool erase_flash` (with confirmation prompt).

---

## 5. Troubleshooting

| Symptom | Fix |
| :--- | :--- |
| `ESP-IDF not found` banner | Open **Settings** and select the folder containing `export.ps1` (Windows) or `export.sh` (Linux/macOS). |
| `PermissionError` on `/dev/ttyACM0` (Linux) | Add your user to `dialout` or `uucp`, then start a new login session. |
| Board does not appear | Make sure you are using a **data** USB-C cable (not charge-only). Hold `BOOT` (`IO0`) while pressing `RST` if needed. |
| `pyserial` missing warning | Run `pip install -r requirements-studio.txt` with the same Python interpreter used to launch `astro_studio.py`. |
| Port busy in USB Drive Mode | Eject the USB drive on the console before flashing (USB PID switches from `0x4002` back to `0x1001`). |
