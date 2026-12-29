<p align="center">
  <img src="https://raw.githubusercontent.com/Zoliex/astro-go/v1.0.0-nightly/assets/astro-go-logo.png" alt="Astro-Go" width="420" />
</p>

## Installation rapide

### 1. Depuis l'image précompilée (recommandé)

Télécharge **`astro-go_1.0.0-nightly_astro-go.img`** (et vérifie optionnellement son empreinte dans `SHA256SUMS.txt`), branche la console en USB-C puis flashe à l'adresse **`0x0`** :

- **Via `esptool`** (Windows, Linux, macOS) :
  ```bash
  esptool.py --chip esp32s3 write_flash --flash_size detect 0x0 astro-go_1.0.0-nightly_astro-go.img
  ```
- **Via le navigateur** : ouvre [esptool-js](https://espressif.github.io/esptool-js/), connecte la console, sélectionne `astro-go_1.0.0-nightly_astro-go.img` à l'adresse `0x0` et clique sur **Program**.

*(Optionnel)* Inscris le numéro de série PCB en NVS sans reflashing complet :
```bash
python3 rg_tool.py --target astro-go --port <PORT> --serial RGC001 set-serial
```

### 2. Depuis AstroGO Flasher (GUI Windows / Linux / macOS)

```bash
pip install -r requirements-studio.txt
# Windows : Launch_AstroGo_Studio.bat
# Linux / macOS : ./launch_astro_studio.sh
```

Voir le guide complet : [`docs/ASTRO_FLASHER_GUIDE.md`](https://github.com/Zoliex/astro-go/blob/v1.0.0-nightly/docs/ASTRO_FLASHER_GUIDE.md).

### 3. Vérification de l'intégrité (SHA-256)

```bash
# Linux / macOS
sha256sum -c SHA256SUMS.txt

# Windows (PowerShell)
Get-FileHash .\astro-go_1.0.0-nightly_astro-go.img -Algorithm SHA256
```

---

## Nouveautés majeures de `v1.0.0-nightly`

### Matériel Astro-Go V2.1.0 (`ESP32-S3-WROOM-1-N16R8`)
- Cible dédiée `astro-go` sous **ESP-IDF v5.3** (`ST7789T3` `320×240` SPI Mode 3, microSD `SPI2_HOST`, DAC I2S `PCM5102A` → `PAM8406`, contrôles GPIO + ADC1, bus I2C0 partagé @ `100 kHz`).
- Nouvelle table de partitions **16 Mo** redimensionnée (`5,69 Mo` utilisés) :
  - `launcher` (`0x010000`, `1280 Ko`)
  - `retro-core` (`0x150000`, `1280 Ko`) — NES, SNES, GB, GBC, G&W, SMS/GG/COL, PCE, Lynx
  - `prboom-go` (`0x290000`, `1024 Ko`) — DOOM
  - `gwenesis` (`0x390000`, `1280 Ko`) — Mega Drive / Genesis
  - `fmsx` (`0x4D0000`, `896 Ko`) — MSX / MSX2
- Correctif `adc_ll_rtc_reset()` au boot pour éviter tout blocage WDT ADC après un reset USB/logiciel.
- Numéro de série **composite infalsifiable** `<ID_NVS>-<SN_ESP_EFUSE>` exposé dans la bannière série, *À propos*, l'USB MSC et BLE `STATUS`.

### Interface Astro-Go Cosmic & animation de démarrage
- Police proportionnelle **Astro 8-bit**, 4 thèmes (`Astro Mars`, `Deep Space`, `Solar Flare`, `Classic`).
- Roue d'accueil sans encadré avec logos authentiques de consoles, transparence des consoles vides et options pour les masquer (accueil / listes).
- Liste de jeux fluide avec barre de recherche et jaquettes prioritaires.
- Animation de démarrage spatiale 8-bit interactive (Mars, martien, fusée, explosion lunaire, logo `ASTROGO` années 80, spinner `Démarrage`) + fondu de luminosité, personnalisable depuis `/sd/retro-go/boot/`.

### Batterie, USB MSC, audio & haptique
- Pont I2C **`STM32F103` (`0x42`) ↔ `MAX17048` (`0x36`)** avec validation **CRC-8/SMBus**.
- **Charge détectée instantanément via la connexion du câble USB** (timeout `250 ms` au débranchement, sans inertie `CRATE`).
- Icône batterie centrée verticalement avec le `%`, **éclair doré sur remplissage émeraude** en charge, et **OSD batterie en jeu** (toast branchement, clignotement faible `<= 10 %` / `0x04` / `0x20`, critique `<= 5 %` / `0x08`, arrêt propre `0x10`) + alertes haptiques.
- Pilote haptique **DRV2605L** (ERM boucle fermée `TS2200 Library C`) avec **auto-détection `{0x5A, 0x5B}`** et auto-récupération.
- **Mode Clé USB (TinyUSB MSC)** accéléré avec barre de progression temps réel et descripteur série dynamique.
- Audio I2S logarithmique (`36 dB`), plafond configurable (`RG_AUDIO_MAX_VOLUME = 10%`) et OSD volume en bas à droite.

### BLE Companion v2.1 & synchronisation SD
- Bluetooth LE (NimBLE) actif au boot et dans tous les menus/popups (Wi-Fi masqué pour préserver la Flash/RAM).
- Nouvelles commandes v2.1 : `include_empty`, `get_settings`/`set_settings`, `export_config`, `mv`, `favorites`/`favorite_set`, `launch`, `input`, `power`, `get_stream`/`get_ack` (100 % rétrocompatible v2.0).
- Synchronisation bidirectionnelle de la configuration dans `/sd/retro-go/config/settings.json`.

### AstroGO Flasher multiplateforme & CI/CD
- Adaptation complète d'**AstroGO Flasher (`astro_studio.py`)**, `rg_tool.py` et `tools/mkfw.py` pour **Windows, Linux et macOS**.
- Compilation automatisée des images et publication des releases via GitHub Actions (`espressif/idf:v5.3`).

---

## Documentation
- [README](https://github.com/Zoliex/astro-go/blob/v1.0.0-nightly/README.md)
- [Guide AstroGO Flasher](https://github.com/Zoliex/astro-go/blob/v1.0.0-nightly/docs/ASTRO_FLASHER_GUIDE.md)
- [Architecture technique](https://github.com/Zoliex/astro-go/blob/v1.0.0-nightly/docs/ARCHITECTURE.md)
- [Protocole BLE Companion v2.1](https://github.com/Zoliex/astro-go/blob/v1.0.0-nightly/docs/ASTRO_MOBILE_PROTOCOL.md)
- [Protocole I2C STM32](https://github.com/Zoliex/astro-go/blob/v1.0.0-nightly/components/retro-go/targets/astro-go/docs/STM32_I2C_PROTOCOL.md)
- [Animation de démarrage](https://github.com/Zoliex/astro-go/blob/v1.0.0-nightly/components/retro-go/targets/astro-go/docs/BOOT_ANIMATION.md)
