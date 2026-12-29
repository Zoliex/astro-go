# Astro-Go — Protocole Companion Mobile (v2.1 — BLE GATT)

Ce document décrit le protocole **Bluetooth Low Energy (NimBLE GATT) v2.1** actif sur la console **Astro-Go V2.1.0 (ESP32-S3)** pour l'application mobile Android **Material You** (100 % rétrocompatible **v2.0**).

> **Note** : le Wi-Fi est **désactivé et masqué** des paramètres du launcher afin de réserver la Flash/RAM au Bluetooth BLE (NimBLE).

---

## 1. Découverte & publicité BLE

| Paramètre | Valeur |
| :--- | :--- |
| **Nom appareil (Scan Response)** | `Astro-Go` |
| **Paquet ADV principal** | Flags (`LE General Discoverable`, `BR/EDR unsupported`) + Service UUID 128-bit |
| **Intervalle ADV** | `100 ms – 150 ms` |
| **MTU préféré** | `512` octets (négocié automatiquement à la connexion) |
| **Sécurité** | Sans appairage forcé (`No IO`, pas de bonding NVS) |
| **Connexions simultanées** | `1` client max |
| **Icône console** | Rune Bluetooth en haut à droite : **gris argent** (visible), **cyan brillant** (connecté) |

---

## 2. Service & Caractéristiques GATT

- **Service UUID (128-bit)** : `a5740001-6f0b-4c9a-9d1e-415354524f47`

| Caractéristique | UUID | Propriétés | Rôle |
| :--- | :--- | :--- | :--- |
| **STATUS** | `a5740002-6f0b-4c9a-9d1e-415354524f47` | `READ`, `NOTIFY` | État général, batterie, SD (`free_mb` + `total_mb`) et `sys` (push auto toutes les `10 s`) |
| **CTRL** | `a5740003-6f0b-4c9a-9d1e-415354524f47` | `WRITE`, `WRITE_NR`, `NOTIFY` | Commandes et réponses **JSON UTF-8** (séparées par `\n`, découpées auto en `MTU - 3`) |
| **DATA** | `a5740004-6f0b-4c9a-9d1e-415354524f47` | `WRITE`, `WRITE_NR`, `NOTIFY` | Flux binaire `[seq:u16 LE][payload...]` pour transfert de fichiers |

> **Ordre little-endian** (référence C NimBLE) :
> `47 4f 52 54 53 41 1e 9d 9a 4c 0b 6f XX 00 74 a5` (`XX` = `01`..`04`).

---

## 3. Format de la caractéristique `STATUS` (v2.1)

Lecture directe (`READ`), notification périodique (`NOTIFY`, toutes les 10 s hors streaming), ou commande `{"cmd":"status"}` (buffer `512` octets) :

```json
{
  "device": "ASTRO-GO",
  "ver": "1.0.0-nightly",
  "serial": "RGC001-7CE8B1B970C8",
  "proto": "2.1",
  "batt": { "ok": true, "pct": 82, "mv": 4020, "chg": 0 },
  "sd": { "ok": true, "free_mb": 27096, "total_mb": 30436 },
  "mtu": 512,
  "sys": {
    "vol": 65,
    "mute": false,
    "bright": 80,
    "theme": 0,
    "usb": false
  }
}
```
> - **`serial`** : numéro de série **composite infalsifiable** au format **`<ID_NVS>-<SN_ESP_EFUSE>`** (ex. `RGC001-7CE8B1B970C8`). `<ID_NVS>` est l'identifiant unitaire stocké en **NVS** (`namespace = "astro"`, `key = "serial"`, écrit via `rg_tool.py --serial` ou *Astro-Go Studio*), et `<SN_ESP_EFUSE>` est la MAC eFuse usine gravée en silicium (`esp_efuse_mac_get_default()`, 12 caractères hex majuscules, non modifiable). Si aucun ID NVS n'est programmé, renvoie `<SN_ESP_EFUSE>`. Exposé à l'identique dans la bannière série, *À propos*, le descripteur USB MSC et `STATUS`.
> - Tant que le co-processeur STM32 (`0x42`) n'est pas flashé, `batt.ok` vaut `false`.

---

## 4. Commandes `CTRL` (JSON RPC)

Chaque commande envoyée sur `CTRL` peut être terminée par `\n` (ou être un objet JSON complet en une seule écriture). Toutes les réponses notifiées sur `CTRL` se terminent par `\n`.

- **Sécurité chemins** : tout chemin doit commencer par `/sd` et ne peut pas contenir `..`.
- **Mode Clé USB** : toutes les commandes SD retournent `{"ok":false,"cmd":"...","err":"sd_locked_usb"}`.
- **Thread-safety FreeRTOS** : `set_settings`, `favorite_set`, `power`, `launch` et `input` sont exécutés sur le thread principal (`retro_loop()` dans `launcher/main/main.c`).

### 4.1 `status`
`{"cmd":"status"}` → renvoie le même JSON que la caractéristique `STATUS`.

### 4.2 `consoles` (support `include_empty` v2.1)
Requête : `{"cmd":"consoles","include_empty":true}` (`include_empty` optionnel, défaut `false`).
Réponse :
```json
{
  "ok": true,
  "cmd": "consoles",
  "list": [
    { "id": "nes", "name": "Nintendo Entertainment System", "folder": "/sd/roms/nes", "count": 199 },
    { "id": "msx", "name": "MSX", "folder": "/sd/roms/msx", "count": 0 }
  ]
}
```

### 4.3 `games` (paginé)
`{"cmd":"games","sys":"nes","offset":0,"limit":40}` (`limit` `1..100`, défaut `40`).

### 4.4 `ls` (paginé)
`{"cmd":"ls","path":"/sd/roms","offset":0,"limit":40}`

### 4.5 `mkdir`, `rm`, `mv` (v2.1)
- `{"cmd":"mkdir","path":"/sd/roms/nes"}` → `{"ok":true,"cmd":"mkdir","path":"..."}`
- `{"cmd":"rm","path":"/sd/roms/nes/jeu.nes"}` → `{"ok":true,"cmd":"rm","path":"..."}`
- `{"cmd":"mv","from":"/sd/roms/nes/ancien.nes","to":"/sd/roms/nes/nouveau.nes"}` → `{"ok":true,"cmd":"mv","to":"..."}` (racine `/sd` interdite, rafraîchit le launcher).

### 4.6 `get_settings` & `set_settings` (v2.1)
Requête lecture : `{"cmd":"get_settings"}`
Réponse :
```json
{
  "ok": true,
  "cmd": "get_settings",
  "vol": 65,
  "mute": false,
  "bright": 80,
  "theme": 0,
  "themes": ["Astro Mars", "Deep Space", "Solar Flare", "Classic"],
  "boot_anim": 1,
  "preview": 1,
  "lang": 1,
  "scroll": 0,
  "start_screen": 0,
  "startup": 1,
  "hide_empty_home": false,
  "hide_empty_lists": true,
  "show_battery_pct": true,
  "haptic_mode": 3,
  "haptic_style": 4,
  "haptic_ok": true
}
```
Requête modification (patch partiel — n'importe quel sous-ensemble) :
`{"cmd":"set_settings","vol":50,"mute":false,"bright":75,"theme":1,"hide_empty_home":true,"show_battery_pct":true,"haptic_mode":3}`
> Passer `haptic_mode` > `0` réinitialise automatiquement le pilote **DRV2605L** (`0x5A`) s'il était inactif. `haptic_ok` est en lecture seule.
Réponse : même objet JSON complet avec `"cmd":"set_settings"`. Les valeurs sont bornées (`vol` `0..100`, `bright` `1..100`), sauvegardées et synchronisées dans **`/sd/retro-go/config/settings.json`** (ainsi que les fichiers `<namespace>.json` pour compatibilité avec les partitions émulateurs) via `gui_save_config()` + `rg_settings_commit()`, et le launcher est redessiné automatiquement.

### 4.7 `power` (v2.1 — différé ~150 ms)
`{"cmd":"power","action":"sleep"|"reboot"|"poweroff"}`
Réponse envoyée **avant** exécution : `{"ok":true,"cmd":"power","action":"sleep"}`.

### 4.8 `launch` (v2.1 — différé ~150 ms)
`{"cmd":"launch","path":"/sd/roms/nes/Super Mario Bros.nes","resume":false,"slot":-1}`
- Vérifie `is_safe_sd_path(path)`, existence du fichier et `application_path_to_file()` (sinon `err: "not_found"`).
- Répond `{"ok":true,"cmd":"launch","path":"..."}` puis ajoute aux récents et appelle `rg_system_switch_app(...)`.

### 4.9 `favorites` & `favorite_set` (v2.1)
- `{"cmd":"favorites"}` → `{"ok":true,"cmd":"favorites","items":[{"sys":"nes","name":"...","path":"/sd/roms/..."}]}`
- `{"cmd":"favorite_set","path":"/sd/roms/...","fav":true}` → `{"ok":true,"cmd":"favorite_set","fav":true}` (invalide et rafraîchit le launcher).

### 4.10 `input` (télécommande virtuelle v2.1)
`{"cmd":"input","key":"up","action":"tap"}`
Clés supportées : `"up"`, `"down"`, `"left"`, `"right"`, `"a"`, `"b"`, `"x"`, `"y"`, `"l"`, `"r"`, `"start"`, `"select"`, `"menu"`, `"option"`, `"vol_up"`, `"vol_down"`.
Réponse : `{"ok":true,"cmd":"input","key":"up"}`.
Pour `vol_up` / `vol_down`, le volume est ajusté de `±5 %` avec affichage de l'OSD volume.

### 4.11 `export_config` (export JSON de la configuration v2.1)
Synchronise sur la carte SD puis exporte `/sd/retro-go/config/settings.json`.

Requête inline (par défaut) : `{"cmd":"export_config"}`
Réponse :
```json
{
  "ok": true,
  "cmd": "export_config",
  "path": "/sd/retro-go/config/settings.json",
  "size": 842,
  "serial": "RGC-001-7CE8B1B970C8",
  "ver": "1.0.0-nightly",
  "config": {
    "global": { ... },
    "launcher": { ... }
  }
}
```
Requête métadonnées seules (pour téléchargement binaire rapide via `get_begin` / `get_stream`) :
`{"cmd":"export_config","meta_only":true}` → renvoie les mêmes champs sans `"config"`.

---

## 5. Transfert de fichiers via `DATA`

Chaque paquet binaire sur `DATA` a la forme : `[seq : u16 LE] [payload : 1 .. chunk octets]`.

### 5.1 Upload (`put_begin` → `DATA` → `put_end`)
1. `{"cmd":"put_begin","path":"/sd/roms/nes/jeu.nes","size":40976}` → `{"ok":true,"cmd":"put_begin","chunk":500}`
2. Écrire `[seq:u16 LE][payload]` sur `DATA` (`WRITE_NO_RSP`). ACK sur `CTRL` toutes les 16 trames : `{"evt":"rx","seq":16,"bytes":8000}`.
3. `{"cmd":"put_end","crc":123456789}` (`crc` optionnel) → `{"ok":true,"cmd":"put_end","bytes":40976,"crc":123456789}`.
4. Annulation : `{"cmd":"put_abort"}`.

### 5.2 Download rapide en flux (`get_stream` / `get_ack` v2.1)
1. `{"cmd":"get_begin","path":"/sd/roms/nes/jeu.nes"}` → `{"ok":true,"cmd":"get_begin","size":40976,"chunk":500}`
2. `{"cmd":"get_stream","offset":0,"len":40976,"chunk":500}` → `{"ok":true,"cmd":"get_stream"}`
3. La console envoie sur `DATA` les paquets `[seq:u16 LE][payload]` par **fenêtres de 16 trames** sans bloquer `CTRL`.
4. Après chaque fenêtre de 16 trames, envoyer `{"cmd":"get_ack","seq":16}` sur `CTRL` pour recevoir la fenêtre suivante.
5. `{"cmd":"get_end"}` pour fermer le fichier.

### 5.3 Download bloc par bloc (compatibilité v2.0 `get_chunk`)
Conservé intact : `{"cmd":"get_chunk","offset":0,"len":500}`.
