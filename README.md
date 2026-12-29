<p align="center">
  <img src="assets/astro-go-logo.png" alt="Astro-Go Logo" width="460" />
</p>

<p align="center">
  <strong>Firmware de console rétro portable ESP32-S3 (basé sur Retro-Go) — interface spatiale 8-bit, audio PCM5102A, retour haptique DRV2605L, clé USB MSC, BLE Companion v2.1 et flasher graphique multiplateforme.</strong>
</p>

<p align="center">
  <a href="https://github.com/Zoliex/astro-go/releases/tag/v1.0.0-nightly"><img src="https://img.shields.io/badge/release-v1.0.0--nightly-f47024?style=for-the-badge" alt="Release v1.0.0-nightly" /></a>
  <img src="https://img.shields.io/badge/MCU-ESP32--S3--N16R8-48c4f8?style=for-the-badge" alt="ESP32-S3-N16R8" />
  <img src="https://img.shields.io/badge/ESP--IDF-v5.3-e7352c?style=for-the-badge" alt="ESP-IDF v5.3" />
  <img src="https://img.shields.io/badge/OS-Windows%20%7C%20Linux%20%7C%20macOS-2ea043?style=for-the-badge" alt="Windows Linux macOS" />
  <a href="COPYING"><img src="https://img.shields.io/badge/license-GPLv2-blue?style=for-the-badge" alt="GPLv2" /></a>
</p>

<p align="center">
  <a href="#-installation-rapide">Installation</a> •
  <a href="#-aperçu">Aperçu</a> •
  <a href="#-fonctionnalités">Fonctionnalités</a> •
  <a href="#-matériel-astro-go-v210">Matériel</a> •
  <a href="#-carte-sd">Carte SD</a> •
  <a href="#-documentation">Documentation</a> •
  <a href="#-licence">Licence</a>
</p>

---

## Installation rapide

### Option 1 — Flasher l'image précompilée (recommandé)

1. Télécharge **`astro-go_1.0.0-nightly_astro-go.img`** et `SHA256SUMS.txt` depuis la [page des Releases](https://github.com/Zoliex/astro-go/releases).
2. Branche la console **Astro-Go** en USB-C à ton ordinateur.
3. Flashe l'image à l'adresse `0x0` :
   - **Ligne de commande (`esptool`)** — Windows, Linux et macOS :
     ```bash
     esptool.py --chip esp32s3 write_flash --flash_size detect 0x0 astro-go_1.0.0-nightly_astro-go.img
     ```
   - **Navigateur (sans rien installer)** : ouvre [esptool-js](https://espressif.github.io/esptool-js/) dans Chrome/Edge, connecte le port série, sélectionne `astro-go_1.0.0-nightly_astro-go.img` à l'adresse **`0x0`**, puis clique sur **Program**.
4. *(Optionnel)* Inscris le numéro de série unitaire du PCB en NVS :
   ```bash
   python3 rg_tool.py --target astro-go --port /dev/ttyACM0 --serial RGC001 set-serial
   ```

> Sur **Linux**, ajoute ton utilisateur au groupe `dialout` (Debian/Ubuntu) ou `uucp` (Arch/Fedora) si l'accès série est refusé : `sudo usermod -aG dialout $USER`.
> Sur **macOS**, sélectionne le port **`/dev/cu.usbmodem*`** (pas `/dev/tty.*`).

### Option 2 — Utiliser AstroGO Flasher (interface graphique Win / Linux / macOS)

[**AstroGO Flasher**](docs/ASTRO_FLASHER_GUIDE.md) est une interface graphique PySide6 en 3 étapes permettant de lire la carte, vérifier l'usage Flash, écrire le numéro de série NVS, compiler et flasher tout ou partie du firmware.

```bash
pip install -r requirements-studio.txt
```

- **Windows** : double-clique sur [`Launch_AstroGo_Studio.bat`](Launch_AstroGo_Studio.bat)
- **Linux / macOS** : `./launch_astro_studio.sh` (ou `python3 astro_studio.py`)

### Option 3 — Compiler depuis les sources (CLI)

Prérequis : **ESP-IDF v5.3**. Guide complet dans [BUILDING.md](BUILDING.md).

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

## Aperçu

<p align="center">
  <img src="assets/boot_anim/preview_scenes.png" alt="Animation de démarrage Astro-Go" width="640" />
</p>

<p align="center">
  <img src="assets/ui/preview_console_logos.png" alt="Logos des consoles et roue d'accueil Astro-Go" width="640" />
</p>

---

## Fonctionnalités

### Systèmes émulés

| Partition | Émulateurs inclus | Taille OTA |
| :--- | :--- | ---: |
| `launcher` | Interface **Astro-Go Cosmic**, BLE Companion v2.1, mode Clé USB MSC, animation de boot | `1280 Ko` |
| `retro-core` | **NES**, **SNES**, **Game Boy**, **Game Boy Color**, **Game & Watch**, **SMS / Game Gear / ColecoVision**, **PC Engine**, **Atari Lynx** | `1280 Ko` |
| `prboom-go` | **DOOM** (PrBoom 2.5.0, mods WAD) | `1024 Ko` |
| `gwenesis` | **Sega Mega Drive / Genesis** | `1280 Ko` |
| `fmsx` | **MSX / MSX2** (fMSX) | `896 Ko` |

### Ajouts et optimisations Astro-Go

- **Interface Astro-Go Cosmic** : police arcade **Astro 8-bit** proportionnelle, roue d'accueil sans encadré avec logos authentiques de consoles (transparence dynamique sur les consoles vides), mode liste fluide avec barre de recherche, 4 thèmes (`Astro Mars`, `Deep Space`, `Solar Flare`, `Classic`), options pour masquer les consoles vides à l'accueil et/ou dans les listes.
- **Animation de démarrage 8-bit** : fondu de luminosité à froid, scène martienne interactive (*Appuyez sur A*), décollage vers la Lune, explosion, logo années 80 `ASTROGO / powered by retro-go` et spinner `Démarrage`, personnalisable via Python ou `/sd/retro-go/boot/` — voir [BOOT_ANIMATION.md](components/retro-go/targets/astro-go/docs/BOOT_ANIMATION.md).
- **Mode Clé USB (TinyUSB MSC)** : détection instantanée du câble USB data, popup épuré avec barre de progression temps réel (`Ne pas débrancher`), descripteur série dynamique `<ID_NVS>-<SN_ESP>`.
- **Bluetooth BLE Companion v2.1 (NimBLE)** : actif dès le boot et dans tous les menus/popups (Wi-Fi masqué pour préserver la Flash/RAM). Permet à l'app mobile Android de lire le statut, synchroniser/exporter `settings.json`, gérer les ROMs (`ls`, `mkdir`, `rm`, `mv`, upload/download en flux rapide `get_stream`), piloter les favoris, lancer un jeu ou envoyer des commandes `input` / `power` — voir [ASTRO_MOBILE_PROTOCOL.md](docs/ASTRO_MOBILE_PROTOCOL.md).
- **Audio I2S calibré** : DAC externe `PCM5102A` → ampli `PAM8406` avec courbe de volume logarithmique (`36 dB`) plafonnée proprement (`RG_AUDIO_MAX_VOLUME = 10%`) et OSD de volume en bas à droite.
- **Retour haptique intelligent (`DRV2605L`)** : profil ERM boucle fermée calibré pour moteur pièce, effets sur les boutons, l'animation de boot, les alertes batterie et le rumble en jeu, avec **auto-détection d'adresse I2C `{0x5A, 0x5B}`** et auto-récupération en cas de veille/reset.
- **Gestion batterie dual-MCU (`STM32F103` + `MAX17048`)** : lecture I2C protégée par CRC-8/SMBus, pourcentage optionnel dans la barre d'état, icône centrée au pixel près avec **éclair de charge instantané piloté par la détection USB**, **OSD batterie en jeu** (toast branchement, clignotement faible `<= 10 %` / critique `<= 5 %` + alertes haptiques) et arrêt propre sur `FLAG_SHUTDOWN_PENDING` — voir [STM32_I2C_PROTOCOL.md](components/retro-go/targets/astro-go/docs/STM32_I2C_PROTOCOL.md).
- **Configuration synchronisée** : tous les paramètres sont persistés et synchronisés en JSON lisible dans `/sd/retro-go/config/settings.json`.
- **Numéro de série composite infalsifiable** : `<ID_NVS>-<SN_ESP_EFUSE>` (ex. `RGC001-7CE8B1B970C8`), combinant l'identifiant unitaire NVS et la MAC eFuse gravée en silicium.
- **Stabilité ESP32-S3** : reset préventif `adc_ll_rtc_reset()` avant la première lecture ADC pour éviter tout blocage WDT après un reset USB/logiciel en cours de conversion.

---

## Matériel Astro-Go V2.1.0

| Sous-système | Composant / Référence | Brochage / Bus ESP32-S3 |
| :--- | :--- | :--- |
| **MCU principal** | `ESP32-S3-WROOM-1-N16R8` (16 Mo Flash, 8 Mo PSRAM) | USB natif `IO19/IO20` (USB-Serial/JTAG & TinyUSB MSC) |
| **Écran LCD** | `ST7789T3` 2,8" `320×240` (`CS` câblé à GND, SPI Mode 3) | `SPI3_HOST` — `MOSI=12`, `CLK=48`, `DC=47`, `RST=3`, `BL=39` |
| **Carte MicroSD** | Lecteur Push-Pull (FAT32, pull-ups 10 kΩ) | `SPI2_HOST` — `CS=10`, `MOSI=11`, `CLK=13`, `MISO=14` |
| **Audio** | DAC `PCM5102A` → jack + ampli classe D `PAM8406` | `I2S` — `BCK=41`, `WS=42`, `DATA=40` |
| **Bus I2C partagé** | `STM32F103C8T6` (`0x42`) + `DRV2605LDGSR` (`0x5A`/`0x5B`) | `SDA=8`, `SCL=9` @ `100 kHz` (pull-ups 2,2 kΩ) |
| **Boutons numériques** | A, B, X, Y, L, R, Vol+, Vol− (actifs BAS) | `A=18`, `B=21`, `X=15`, `Y=5`, `L=16`, `R=17`, `V+=2`, `V-=1` |
| **Boutons analogiques** | Échelle résistive (D-Pad, Start, Select, Menu) | `ADC1_CH6=IO7` (U/D), `CH5=IO6` (L/R), `CH3=IO4` (ST/SEL/MENU) |
| **Batterie & Power** | `IP2312` + `MAX17048` (`0x36`) via `STM32F103C8T6` | Pont I2C `0x42`, `KEEP_ON` / `BTN_PWR` gérés par le STM32 |

### Table des partitions (16 Mo Flash — `5,69 Mo` utilisés)

| Partition | Type | Offset | Taille |
| :--- | :--- | :--- | ---: |
| `nvs` | `data/nvs` | `0x009000` | `16 Ko` |
| `otadata` | `data/ota` | `0x00D000` | `8 Ko` |
| `phy_init` | `data/phy` | `0x00F000` | `4 Ko` |
| `launcher` | `app/ota_0` | `0x010000` | `1280 Ko` |
| `retro-core` | `app/ota_1` | `0x150000` | `1280 Ko` |
| `prboom-go` | `app/ota_2` | `0x290000` | `1024 Ko` |
| `gwenesis` | `app/ota_3` | `0x390000` | `1280 Ko` |
| `fmsx` | `app/ota_4` | `0x4D0000` | `896 Ko` |

---

## Carte SD

Formate la carte microSD en **FAT32** et utilise l'arborescence suivante :

```text
/sd/
├── roms/
│   ├── nes/          # Jeux NES (.nes, .zip)
│   ├── snes/         # Jeux SNES (.sfc, .smc)
│   ├── gb/           # Game Boy (.gb)
│   ├── gbc/          # Game Boy Color (.gbc)
│   ├── gw/           # Game & Watch (.gw, LCD-Game-Shrinker)
│   ├── sms/          # Master System (.sms)
│   ├── gg/           # Game Gear (.gg)
│   ├── md/           # Mega Drive / Genesis (.md, .bin)
│   ├── col/          # ColecoVision (.col)
│   ├── pce/          # PC Engine (.pce)
│   ├── lnx/          # Atari Lynx (.lnx)
│   ├── doom/         # DOOM (.wad)
│   └── msx/          # MSX (.rom, .mx1, .mx2)
├── romart/           # Jaquettes PNG (160×168) par nom ou CRC32
└── retro-go/
    ├── bios/         # gb_bios.bin, gbc_bios.bin, fds_bios.bin, msx/...
    ├── boot/         # (Optionnel) sprites PNG et boot.wav personnalisés
    └── config/
        └── settings.json   # Configuration globale synchronisée
```

---

## Documentation

| Document | Contenu |
| :--- | :--- |
| [**docs/ASTRO_FLASHER_GUIDE.md**](docs/ASTRO_FLASHER_GUIDE.md) | Guide complet d'**AstroGO Flasher** (Windows, Linux, macOS) |
| [**docs/ARCHITECTURE.md**](docs/ARCHITECTURE.md) | Architecture logicielle/matérielle, flux I2C/USB/BLE et choix techniques |
| [**docs/ASTRO_MOBILE_PROTOCOL.md**](docs/ASTRO_MOBILE_PROTOCOL.md) | Spécification complète du protocole **BLE Companion v2.1** |
| [**STM32_I2C_PROTOCOL.md**](components/retro-go/targets/astro-go/docs/STM32_I2C_PROTOCOL.md) | Protocole I2C `STM32F103` (`0x42`) ↔ `ESP32-S3` et CRC-8/SMBus |
| [**BOOT_ANIMATION.md**](components/retro-go/targets/astro-go/docs/BOOT_ANIMATION.md) | Personnalisation des sprites et de l'audio de démarrage |
| [**BUILDING.md**](BUILDING.md) | Compilation CLI multiplateforme avec `rg_tool.py` et ESP-IDF v5.3 |
| [**CHANGELOG.md**](CHANGELOG.md) | Journal complet des modifications |
| [**RELEASE_NOTES_v1.0.0-nightly.md**](docs/RELEASE_NOTES_v1.0.0-nightly.md) | Notes de version de la release `v1.0.0-nightly` |

---

## Crédits & remerciements

**Astro-Go** est un fork profondément personnalisé de [**Retro-Go**](https://github.com/ducalex/retro-go) par `ducalex` et sa communauté. Merci également aux auteurs des cœurs intégrés : `Go-Play`, `HuExpress`, `libretro-handy`, `Snes9x 2005`, `PrBoom 2.5.0`, `Gwenesis` (`bzhxx`), `lcd-game-emulator` (`bzhxx`), `fMSX` (Marat Fayzullin) et `lodepng`.

## Licence

Ce projet est distribué sous licence **[GPLv2](COPYING)**, à l'exception des composants tiers soumis à leurs licences propres (`fmsx`, `handy-go`).
