# Guide d'utilisation — AstroGO Flasher (`astro_studio.py`)

**AstroGO Flasher** est l'utilitaire graphique multiplateforme (**Windows**, **Linux**, **macOS**) en PySide6 permettant de lire une console **Astro-Go**, gérer son numéro de série unitaire (`NVS`), visualiser l'usage Flash et compiler/flasher tout ou partie du firmware.

---

## 1. Prérequis

1. **Python 3.10+** (testé jusqu'à Python 3.14)
2. **ESP-IDF v5.3** installé localement
3. Dépendances Python de l'interface graphique :
   ```bash
   pip install -r requirements-studio.txt
   ```
   *(Installe `PySide6>=6.6.0` et `pyserial>=3.5`.)*

### Chemins ESP-IDF détectés automatiquement

| Système | `IDF_PATH` (si env non défini) | `IDF_TOOLS_PATH` | Script sourcé |
| :--- | :--- | :--- | :--- |
| **Windows** | `C:\esp\v5.3\esp-idf` | `C:\Espressif` | `export.ps1` via PowerShell |
| **Linux** | `~/esp/v5.3/esp-idf` ou `~/esp/esp-idf` ou `/opt/esp-idf` | `~/.espressif` | `export.sh` via `bash` |
| **macOS** | `~/esp/v5.3/esp-idf` ou `~/esp/esp-idf` ou `/opt/esp-idf` | `~/.espressif` | `export.sh` via `bash` |

Si ton installation ESP-IDF se trouve ailleurs, clique sur **Paramètres** dans l'en-tête pour définir `IDF_PATH` et `IDF_TOOLS_PATH` (enregistrés localement dans `astro_studio_config.json`, ignoré par Git).

### Permissions série par OS

- **Windows** : aucun driver supplémentaire requis pour l'ESP32-S3 natif (`USB-Serial/JTAG`, `VID:303A`).
- **Linux** : ajoute ton utilisateur au groupe d'accès série puis déconnecte-toi / reconnecte-toi :
  ```bash
  sudo usermod -aG dialout "$USER"   # Debian / Ubuntu / Linux Mint
  sudo usermod -aG uucp "$USER"      # Arch Linux / Fedora / Manjaro
  ```
- **macOS** : utilise le port **`/dev/cu.usbmodem*`**. AstroGO Flasher masque automatiquement le doublon `/dev/tty.*` pour éviter les blocages DCD d'`esptool`.

---

## 2. Lancement

- **Windows** : double-clique sur **`Launch_AstroGo_Studio.bat`** (détecte automatiquement `pyw -3`, `pythonw`, `py -3` ou `python`).
- **Linux / macOS** :
  ```bash
  chmod +x launch_astro_studio.sh   # une seule fois
  ./launch_astro_studio.sh
  ```
  *(Utilise `.venv/bin/python` automatiquement s'il existe, sinon `python3`.)*

---

## 3. Utilisation en 3 étapes

### Étape 1 — Sélectionner la carte
1. Branche la console **Astro-Go** en USB-C. La liste des ports se rafraîchit automatiquement toutes les `2,5 s`.
2. Les ports `ESP32-S3` (`VID:303A`) sont mis en haut de la liste.
3. Clique sur **Lire** pour récupérer :
   - l'adresse **MAC** et le **SN ESP eFuse** (12 caractères hex, ex. `7CE8B1B970C8`),
   - le **SN du PCB** stocké en **NVS** (`astro/serial`, ex. `RGC001`),
   - le **firmware** et la **table des partitions** installés.
4. Saisis (ou laisse vide pour conserver l'existant) le **SN du PCB** (1–31 caractères : `A-Z`, `a-z`, `0-9`, `.`, `_`, `-`). L'aperçu affiche le numéro composite final :
   ```text
   RGC001-7CE8B1B970C8
   ```

> Si la mémoire flash est vide, l'application bascule automatiquement en mode **« Première initialisation »** et présélectionne les 5 parties du firmware.

### Étape 2 — Choisir les parties du firmware
- Coche une ou plusieurs partitions : `launcher`, `retro-core`, `prboom-go`, `gwenesis`, `fmsx` (raccourcis **Launcher seul** / **Tout**).
- Coche **Recompiler avant l'upload** pour recompiler via `rg_tool.py` avant de flasher. Sinon, seuls les binaires déjà présents dans `<app>/build/<app>.bin` sont envoyés.

### Étape 3 — Uploader
- **Uploader** : flashe les partitions sélectionnées sans écraser les autres partitions ni la NVS (sauf si un nouveau SN PCB est saisi).
- **Installation vierge / Première initialisation** : génère et flashe l'image complète à `0x0` (bootloader + table des partitions + 5 applications + SN NVS optionnel).
- **Annuler** : interrompt proprement le processus enfant (`taskkill /F /T` sous Windows, `killpg` sous Linux/macOS).

---

## 4. Fenêtre « Config carte »

Accessible depuis l'en-tête dès qu'une carte est détectée :
- Informations matérielles (port, puce, MAC, SN ESP, firmware, version ESP-IDF).
- **Barre segmentée d'usage Flash** (avec info-bulles par partition et légende).
- **Éditer le SN du PCB (NVS)** : écrit uniquement la partition NVS (`astro/serial`) via `rg_tool.py set-serial`.
- **Actualiser (Lire)** : relit la carte.
- **Redémarrer** : envoie un reset matériel via la ligne RTS.
- **Effacer Flash & SPIFFS** : effacement complet (`esptool erase_flash`, avec confirmation).

---

## 5. Dépannage

| Symptôme | Solution |
| :--- | :--- |
| Bandeau `ESP-IDF introuvable` | Ouvre **Paramètres** et sélectionne le dossier contenant `export.ps1` (Windows) ou `export.sh` (Linux/macOS). |
| `PermissionError` sur `/dev/ttyACM0` (Linux) | Ajoute ton utilisateur au groupe `dialout` ou `uucp`, puis rouvre ta session. |
| La carte n'apparaît pas | Vérifie que le câble USB est bien **data** (pas uniquement charge). Si nécessaire, maintiens `BOOT` (`IO0`) pendant un appui sur `RST`. |
| `Module 'pyserial' manquant` | Exécute `pip install -r requirements-studio.txt` avec le même Python que celui qui lance `astro_studio.py`. |
| Port occupé par le mode Clé USB | Éjecte la clé USB sur la console avant de lancer un flash (le PID change de `0x4002` à `0x1001`). |
