# Compilation d'Astro-Go

Astro-Go repose sur **ESP-IDF v5.3** (cible `esp32s3` pour le PCB **Astro-Go V2.1.0**) et utilise [`rg_tool.py`](rg_tool.py) pour orchestrer la compilation multi-applications, la génération d'image complète (`.img`) et la programmation du numéro de série NVS.

> Pour une utilisation graphique simplifiée (Windows, Linux, macOS), consulte le [Guide AstroGO Flasher](docs/ASTRO_FLASHER_GUIDE.md).

---

## 1. Prérequis

- **[ESP-IDF v5.3](https://docs.espressif.com/projects/esp-idf/en/release-v5.3/esp32s3/get-started/index.html)**
- **Python 3.10+**
- *(Optionnel, pour l'interface graphique)* `pip install -r requirements-studio.txt`

Les versions des composants gérés (`esp_tinyusb` / `tinyusb`) sont verrouillées dans `launcher/dependencies.lock` et téléchargées automatiquement par ESP-IDF lors du premier build.

---

## 2. Activer l'environnement ESP-IDF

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

## 3. Commandes principales (`rg_tool.py`)

Utilise `python3` sur Linux/macOS et `python` sur Windows.

| Action | Commande |
| :--- | :--- |
| Compiler les 5 apps | `python3 rg_tool.py --target astro-go build` |
| Compiler + générer l'image `.img` complète | `python3 rg_tool.py --target astro-go build-img` |
| Compiler + flasher une installation vierge | `python3 rg_tool.py --target astro-go --port /dev/ttyACM0 install --serial RGC001` |
| Flasher uniquement le `launcher` | `python3 rg_tool.py --target astro-go --port /dev/ttyACM0 flash launcher` |
| Écrire uniquement le SN PCB en NVS | `python3 rg_tool.py --target astro-go --port /dev/ttyACM0 --serial RGC001 set-serial` |
| Moniteur série | `python3 rg_tool.py --target astro-go --port /dev/ttyACM0 monitor launcher` |
| Build propre (`clean` + `.img`) | `python3 rg_tool.py --target astro-go release` |

> Sur **macOS**, remplace `/dev/ttyACM0` par `/dev/cu.usbmodem*`. Sur **Windows**, remplace par `COM8` (ou le port affiché dans le Gestionnaire de périphériques).

### Applications disponibles
- `launcher` : menu Astro-Go Cosmic, BLE Companion v2.1, USB MSC, animation de démarrage (`1280 Ko`)
- `retro-core` : NES, SNES, GB, GBC, Game & Watch, SMS/GG/COL, PCE, Lynx (`1280 Ko`)
- `prboom-go` : DOOM (`1024 Ko`)
- `gwenesis` : Sega Mega Drive / Genesis (`1280 Ko`)
- `fmsx` : MSX / MSX2 (`896 Ko`)

---

## 4. Flasher une image `.img` directement avec `esptool`

```bash
esptool.py --chip esp32s3 -p /dev/ttyACM0 -b 460800 write_flash --flash_size detect 0x0 astro-go_1.0.0-nightly_astro-go.img
```

---

## 5. Régénérer les assets (optionnel)

```bash
python3 tools/build_boot_assets.py              # Sprites + audio de boot + aperçus
python3 tools/build_boot_assets.py --keep-audio # Garde assets/boot_anim/audio/boot.wav
python3 tools/build_console_logos.py            # Logos des consoles
python3 tools/build_astro_font.py               # Police Astro 8-bit
python3 tools/build_ui_assets.py                # Icônes et boutons UI
```

---

## 6. Build Docker

```bash
docker build -t astro-go:latest .
docker run --rm -v "$(pwd)/out:/out" astro-go:latest sh -c "cp /app/astro-go_*.img /out/"
```

---

## 7. Autres guides développeur

- [docs/ASTRO_FLASHER_GUIDE.md](docs/ASTRO_FLASHER_GUIDE.md) — interface graphique **AstroGO Flasher**
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) — architecture technique complète
- [docs/ASTRO_MOBILE_PROTOCOL.md](docs/ASTRO_MOBILE_PROTOCOL.md) — protocole BLE Companion v2.1
- [PORTING.md](PORTING.md) — porter Astro-Go / Retro-Go vers une autre carte
- [THEMING.md](THEMING.md) — créer un thème
- [LOCALIZATION.md](LOCALIZATION.md) — ajouter/modifier une traduction
