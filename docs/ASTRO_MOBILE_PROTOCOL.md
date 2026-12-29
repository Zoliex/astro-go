# Astro-Go — Mobile Companion Protocol (v2.1 — BLE GATT)

This document specifies the **Bluetooth Low Energy (NimBLE GATT) v2.1** protocol running on the **Astro-Go V2.1.0 (ESP32-S3)** console for the companion Android **Material You** app (100% backward compatible with **v2.0**).

> **Note**: Wi-Fi is **disabled and hidden** in launcher settings to reserve Flash and RAM for BLE (NimBLE).

---

## 1. Discovery & Advertising

| Parameter | Value |
| :--- | :--- |
| **Device Name (Scan Response)** | `Astro-Go` |
| **Primary ADV Packet** | Flags (`LE General Discoverable`, `BR/EDR unsupported`) + 128-bit Service UUID |
| **ADV Interval** | `100 ms – 150 ms` |
| **Preferred MTU** | `512` bytes (negotiated automatically on connect) |
| **Security** | No forced pairing (`No IO`, no NVS bonding) |
| **Concurrent Connections** | `1` client max |
| **Console Status Icon** | Top-right Bluetooth rune: **silver gray** (advertising), **bright cyan** (connected) |

---

## 2. GATT Service & Characteristics

- **Service UUID (128-bit)**: `a5740001-6f0b-4c9a-9d1e-415354524f47`

| Characteristic | UUID | Properties | Role |
| :--- | :--- | :--- | :--- |
| **STATUS** | `a5740002-6f0b-4c9a-9d1e-415354524f47` | `READ`, `NOTIFY` | General status, battery, SD (`free_mb` + `total_mb`), and `sys` (auto-pushed every `10 s`) |
| **CTRL** | `a5740003-6f0b-4c9a-9d1e-415354524f47` | `WRITE`, `WRITE_NR`, `NOTIFY` | **UTF-8 JSON** commands & responses (`\n`-delimited, auto-chunked to `MTU - 3`) |
| **DATA** | `a5740004-6f0b-4c9a-9d1e-415354524f47` | `WRITE`, `WRITE_NR`, `NOTIFY` | Binary stream `[seq:u16 LE][payload...]` for file transfers |

> **Little-endian byte order** (NimBLE C definition):
> `47 4f 52 54 53 41 1e 9d 9a 4c 0b 6f XX 00 74 a5` (`XX` = `01`..`04`).

---

## 3. `STATUS` Characteristic Payload (v2.1)

Direct `READ`, periodic `NOTIFY` (every 10 s when not streaming), or `{"cmd":"status"}` (`512`-byte buffer):

```json
{
  "device": "ASTRO-GO",
  "ver": "1.1.0",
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
> - **`serial`**: tamper-proof **composite serial number** in **`<NVS_ID>-<EFUSE_MAC_HEX>`** format (e.g. `RGC001-7CE8B1B970C8`). `<NVS_ID>` is the unit PCB ID stored in **NVS** (`namespace = "astro"`, `key = "serial"`, written via `rg_tool.py --serial` or **astro-go flasher**). `<EFUSE_MAC_HEX>` is the factory-fused silicon MAC (`esp_efuse_mac_get_default()`, 12 uppercase hex chars). Falls back to `<EFUSE_MAC_HEX>` if no NVS ID is set. Exposed identically in the serial banner, *About*, USB MSC descriptor, and `STATUS`.
> - If the STM32 bridge (`0x42`) is absent or has not answered yet, `batt.ok` is `false`.

---

## 4. `CTRL` Commands (JSON RPC)

Incoming commands on `CTRL` may be `\n`-terminated or sent as a single JSON object per write. All responses notified on `CTRL` end with `\n`.

- **Path safety**: every path must start with `/sd` and must not contain `..`.
- **USB Drive Mode**: all SD commands return `{"ok":false,"cmd":"...","err":"sd_locked_usb"}`.
- **FreeRTOS thread-safety**: `set_settings`, `favorite_set`, `power`, `launch`, and `input` run on the main thread (`retro_loop()` in `launcher/main/main.c`).

### 4.1 `status`
`{"cmd":"status"}` → returns the same JSON object as the `STATUS` characteristic.

### 4.2 `consoles` (`include_empty` v2.1)
Request: `{"cmd":"consoles","include_empty":true}` (`include_empty` optional, default `false`).
Response:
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

### 4.3 `games` (paginated)
`{"cmd":"games","sys":"nes","offset":0,"limit":40}` (`limit` `1..100`, default `40`).

### 4.4 `ls` (paginated)
`{"cmd":"ls","path":"/sd/roms","offset":0,"limit":40}`

### 4.5 `mkdir`, `rm`, `mv` (v2.1)
- `{"cmd":"mkdir","path":"/sd/roms/nes"}` → `{"ok":true,"cmd":"mkdir","path":"..."}`
- `{"cmd":"rm","path":"/sd/roms/nes/game.nes"}` → `{"ok":true,"cmd":"rm","path":"..."}`
- `{"cmd":"mv","from":"/sd/roms/nes/old.nes","to":"/sd/roms/nes/new.nes"}` → `{"ok":true,"cmd":"mv","to":"..."}` (`/sd` root forbidden; triggers launcher refresh).

### 4.6 `get_settings` & `set_settings` (v2.1)
Read request: `{"cmd":"get_settings"}`
Response:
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
Update request (partial patch — any subset of fields):
`{"cmd":"set_settings","vol":50,"mute":false,"bright":75,"theme":1,"hide_empty_home":true,"show_battery_pct":true,"haptic_mode":3}`
> Setting `haptic_mode > 0` automatically re-initializes the **DRV2605L** driver if it was inactive. `haptic_ok` is read-only.
Response: full settings JSON with `"cmd":"set_settings"`. Values are clamped (`vol` `0..100`, `bright` `1..100`), persisted and synced to **`/sd/retro-go/config/settings.json`** (plus legacy `<namespace>.json` files for emulator partitions) via `gui_save_config()` + `rg_settings_commit()`, and the launcher redraws automatically.

### 4.7 `power` (v2.1 — deferred ~150 ms)
`{"cmd":"power","action":"sleep"|"reboot"|"poweroff"}`
Response is sent **before** execution: `{"ok":true,"cmd":"power","action":"sleep"}`.

### 4.8 `launch` (v2.1 — deferred ~150 ms)
`{"cmd":"launch","path":"/sd/roms/nes/Super Mario Bros.nes","resume":false,"slot":-1}`
- Validates `is_safe_sd_path(path)`, file existence, and `application_path_to_file()` (returns `err: "not_found"` otherwise).
- Replies `{"ok":true,"cmd":"launch","path":"..."}`, adds to recents, and calls `rg_system_switch_app(...)`.

### 4.9 `favorites` & `favorite_set` (v2.1)
- `{"cmd":"favorites"}` → `{"ok":true,"cmd":"favorites","items":[{"sys":"nes","name":"...","path":"/sd/roms/..."}]}`
- `{"cmd":"favorite_set","path":"/sd/roms/...","fav":true}` → `{"ok":true,"cmd":"favorite_set","fav":true}` (invalidates and refreshes the launcher).

### 4.10 `input` (virtual remote v2.1)
`{"cmd":"input","key":"up","action":"tap"}`
Supported keys: `"up"`, `"down"`, `"left"`, `"right"`, `"a"`, `"b"`, `"x"`, `"y"`, `"l"`, `"r"`, `"start"`, `"select"`, `"menu"`, `"option"`, `"vol_up"`, `"vol_down"`.
Response: `{"ok":true,"cmd":"input","key":"up"}`.
For `vol_up` / `vol_down`, volume changes by `±5%` and displays the volume OSD.

### 4.11 `export_config` (config JSON export v2.1)
Flushes settings to SD then exports `/sd/retro-go/config/settings.json`.

Inline request (default): `{"cmd":"export_config"}`
Response:
```json
{
  "ok": true,
  "cmd": "export_config",
  "path": "/sd/retro-go/config/settings.json",
  "size": 842,
  "serial": "RGC001-7CE8B1B970C8",
  "ver": "1.1.0",
  "config": {
    "global": { ... },
    "launcher": { ... }
  }
}
```
Metadata-only request (for fast download via `get_begin` / `get_stream`):
`{"cmd":"export_config","meta_only":true}` → returns the same fields without `"config"`.

---

## 5. Binary File Transfers via `DATA`

Every binary packet sent on `DATA` follows: `[seq : u16 LE] [payload : 1 .. chunk bytes]`.

### 5.1 Upload (`put_begin` → `DATA` → `put_end`)
1. `{"cmd":"put_begin","path":"/sd/roms/nes/game.nes","size":40976}` → `{"ok":true,"cmd":"put_begin","chunk":500}`
2. Write `[seq:u16 LE][payload]` on `DATA` (`WRITE_NO_RSP`). Console ACKs every 16 frames on `CTRL`: `{"evt":"rx","seq":16,"bytes":8000}`.
3. `{"cmd":"put_end","crc":123456789}` (`crc` optional) → `{"ok":true,"cmd":"put_end","bytes":40976,"crc":123456789}`.
4. Cancel: `{"cmd":"put_abort"}`.

### 5.2 Fast Windowed Download (`get_stream` / `get_ack` v2.1)
1. `{"cmd":"get_begin","path":"/sd/roms/nes/game.nes"}` → `{"ok":true,"cmd":"get_begin","size":40976,"chunk":500}`
2. `{"cmd":"get_stream","offset":0,"len":40976,"chunk":500}` → `{"ok":true,"cmd":"get_stream"}`
3. Console streams `[seq:u16 LE][payload]` packets on `DATA` in **windows of 16 frames** without blocking `CTRL`.
4. After each 16-frame window, send `{"cmd":"get_ack","seq":16}` on `CTRL` to trigger the next window.
5. `{"cmd":"get_end"}` closes the file.

### 5.3 Chunk-by-Chunk Download (v2.0 compatibility `get_chunk`)
Retained intact: `{"cmd":"get_chunk","offset":0,"len":500}`.
