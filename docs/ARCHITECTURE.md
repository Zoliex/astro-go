# Architecture technique — Astro-Go V2.1.0

Ce document synthétise l'architecture logicielle et matérielle du firmware **Astro-Go v1.0.0-nightly**, son fonctionnement interne et les choix de conception clés.

---

## 1. Vue d'ensemble dual-MCU

```text
                       ┌────────────────────────────┐
                       │    ESP32-S3-WROOM-1-N16R8  │
   ST7789T3 (SPI3) ◄──┤   16 Mo Flash / 8 Mo PSRAM  ├──► MicroSD FAT32 (SPI2)
   PCM5102A (I2S)  ◄──┤   FreeRTOS + ESP-IDF v5.3   ├──► USB-C (JTAG / TinyUSB MSC)
   Boutons ADC/GPIO──►│   BLE NimBLE GATT v2.1      │
                       └─────────────┬──────────────┘
                                     │ I2C0 @ 100 kHz (SDA=8, SCL=9)
                       ┌─────────────┴──────────────┐
                       │                            │
             ┌─────────▼──────────┐       ┌─────────▼──────────┐
             │  DRV2605LDGSR      │       │  STM32F103C8T6     │
             │  Addr: 0x5A / 0x5B │       │  Esclave I2C2: 0x42│
             │  Moteur ERM pièce  │       │  Bouton PWR/KEEP_ON│
             └────────────────────┘       └─────────┬──────────┘
                                                    │ I2C1 (PB6/PB7)
                                          ┌─────────▼──────────┐
                                          │  MAX17048 (0x36)   │
                                          │  Jauge batterie    │
                                          └────────────────────┘
```

---

## 2. Sous-systèmes implémentés

### 2.1 Bus I2C partagé & pilote haptique (`rg_i2c.c`, `rg_haptic.c`)
- Le bus `I2C_NUM_0` (`SDA=GPIO8`, `SCL=GPIO9`, `100 kHz`, pull-ups externes `2,2 kΩ`) est partagé entre le co-processeur **STM32F103** (`0x42`) et le pilote haptique **DRV2605L**.
- Un mutex `i2c_lock` protège toutes les transactions entre `input_task`, `haptic_task` et `system_monitor_task`.
- **Auto-détection `{0x5A, 0x5B}`** : `drv2605_probe_status()` sonde silencieusement `0x5A` puis `0x5B` avec `rg_i2c_probe()`, vérifie le `chip ID` (`7` = DRV2605L, `3` = DRV2605) et gère un repli *split-read* si nécessaire. Si une lecture échoue en cours d'exécution (`drv2605_ensure_awake()`), la sonde est relancée et la configuration (mode, librairie, calibration sauvegardée en NVS/`settings.json`) est restaurée automatiquement.
- **Calibration ERM boucle fermée** : `TS2200 Library C` (optimisée pour moteurs ERM pièce), tension nominale `2,8 V` (`0x84`) et clamp `3,8 V` (`0xB4`) sur rail `+5V` pour un freinage actif net.

### 2.2 Batterie, détection de charge USB & OSD en jeu (`rg_input.c`, `rg_display.c`, `rg_system.c`)
- Le **STM32 (`0x42`)** expose `REG_BATTERY (0x01)` (8 octets protégés par **CRC-8/SMBus**). L'ESP32 lit la tension, le SOC fractionnaire et les alertes `0x04` (`FLAG_LOW_ALERT`), `0x20` (`FLAG_HW_ALRT_PIN`), `0x08` (`FLAG_CRITICAL_ALERT`) et `0x10` (`FLAG_SHUTDOWN_PENDING`).
- **Résilience I2C** : un compteur tolère jusqu'à 2 erreurs transitoires consécutives sans faire clignoter/disparaître l'icône batterie.
- **Charge pilotée par USB** : la détection `CRATE` du STM32 ayant trop d'inertie au débranchement, `battery.charging` suit **exclusivement** `rg_system_usb_data_connected()` (basé sur la progression du compteur SOF `USB_SERIAL_JTAG.fram_num.sof_frame_index`, protégé par `portMUX_TYPE` dual-core, avec timeout de `250 ms` au débranchement).
- **OSD batterie en jeu (`60×18` px)** : rendu directement dans le flux SPI via `draw_on_screen_display()`, indépendant du FPS et compatible avec les mises à jour partielles :
  - Branchement USB : toast cyan/émeraude (`2,5 s`) + clic haptique.
  - Batterie faible (`<= 10 %` ou `0x04`/`0x20`) : clignotement rouge (`~0,9 s`) + vibration `BUMP`.
  - Batterie critique (`<= 5 %` ou `0x08`) : clignotement rapide rouge avec `!XX%` doré + double clic haptique.
  - Extinction sécurité (`0x10`) : `rg_system_shutdown()` puis commande `0xA5` dans `REG_CONTROL (0x02)`.
- **Barre d'état du launcher (`rg_gui.c`)** : icône `20×9` centrée verticalement avec le texte `%` (police Astro 8-bit) et éclair doré 7×7 avec contour noir lorsque `charging` est actif.

### 2.3 Entrées & correctif ADC ESP32-S3 (`rg_input.c`)
- Boutons principaux numériques en `INPUT_PULLUP` actifs BAS + D-Pad / Start / Select / Menu sur 3 canaux `ADC1` avec filtrage médian 4 échantillons.
- **Correctif watchdog** : `adc_ll_rtc_reset()` est exécuté sur ESP32-S3 avant la première conversion `adc1_get_raw()` afin de débloquer le FSM RTC SAR ADC si un reset USB/logiciel survient pendant une lecture.

### 2.4 Audio I2S (`rg_audio.c`, `drivers/audio/i2s.c`)
- Sortie vers `PCM5102A` → `PAM8406` avec courbe logarithmique perceptuelle de `36 dB` (`RG_AUDIO_VOL_DB_RANGE`) et plafond configurable (`RG_AUDIO_MAX_VOLUME = 10%` pour éviter l'écrêtage à 3,3 V).
- OSD volume `60×20` en bas à droite aux couleurs du thème actif.

### 2.5 Mode Clé USB MSC (`launcher/main/usb_msc.c`)
- Implémenté via **TinyUSB (`esp_tinyusb` 1.7.6~2)** verrouillé par `launcher/dependencies.lock`.
- Popup compact `232×98` avec mise à jour SPI partielle rapide de la barre de progression (`232×12`) pour rester fluide pendant les transferts et afficher clairement `Ne pas débrancher`.
- Descripteur série USB renseigné dynamiquement avec `rg_system_get_serial()`.

### 2.6 Bluetooth BLE Companion v2.1 (`launcher/main/ble_companion.c`)
- Démarre dans `app_main()` **avant** l'animation de boot et reste actif dans tous les menus et boîtes de dialogue (`rg_gui_set_dialog_tick_cb()`).
- **Thread-safety FreeRTOS stricte** : la tâche `ble_worker_task` n'appelle jamais de fonction UI, `rg_system_switch_app`, `rg_system_sleep/restart/shutdown` ni `rg_settings_commit` directement — toute action mutante passe par une file/requête protégée par mutex et consommée par `retro_loop()` dans `launcher/main/main.c`.
- Protocole détaillé : [ASTRO_MOBILE_PROTOCOL.md](ASTRO_MOBILE_PROTOCOL.md).

### 2.7 Synchronisation `settings.json` & numéro de série infalsifiable (`rg_settings.c`, `rg_system.c`)
- Tous les namespaces (hors `boot`) sont synchronisés de manière bidirectionnelle avec `/sd/retro-go/config/settings.json` (JSON valide sans octet NUL final), tout en conservant les fichiers `<namespace>.json` pour compatibilité avec les partitions émulateurs.
- `rg_system_get_serial()` lit l'identifiant unitaire NVS (`astro/serial`) et concatène dynamiquement la MAC eFuse usine (`esp_efuse_mac_get_default()`) sous la forme **`<ID_NVS>-<SN_ESP_EFUSE>`**.

---

## 3. Pipeline graphique & assets Python

| Script | Entrée | Sortie générée |
| :--- | :--- | :--- |
| `tools/build_boot_assets.py` | `tools/boot_sprites.py` ou `assets/boot_anim/sprites/*.png` | `launcher/main/boot_anim_assets.h`, `assets/boot_anim/preview_*.png`, `boot.wav` |
| `tools/build_console_logos.py` | Définitions vectorielles / bitmaps | `launcher/main/console_logos.h`, `assets/ui/preview_console_logos.png` |
| `tools/build_astro_font.py` | Police bitmap 8-bit | `components/retro-go/fonts/Astro8bit.c`, `assets/ui/preview_font_astro.png` |
| `tools/build_ui_assets.py` | `tools/ui_sprites.py` | `launcher/main/ui_assets.h`, `components/retro-go/bitmaps/ui_buttons.h` |
| `tools/build_hourglass.py` | Sprite sablier | `components/retro-go/bitmaps/image_hourglass.h` |

---

## 4. Intégration continue & Releases

- **CI (`.github/workflows/ci.yml`)** : à chaque push sur `master` ou PR, vérifie la syntaxe Python (`astro_studio.py`, `rg_tool.py`, `tools/mkfw.py`), compile l'image complète `astro-go_*.img` dans `espressif/idf:v5.3` et publie l'artefact.
- **Release (`.github/workflows/release.yml`)** : à chaque tag `v*`, compile l'image complète, génère `SHA256SUMS.txt`, marque automatiquement les tags `-nightly`/`-alpha`/`-beta`/`-rc` en *pre-release* et publie la Release GitHub avec les notes associées.
