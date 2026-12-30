# Technical Architecture — Astro-Go V2.1.0

This document summarizes the hardware and software architecture of the **Astro-Go v1.2.0** firmware, how each subsystem works, and key engineering decisions.

---

## 1. Dual-MCU Overview

```text
                       ┌────────────────────────────┐
                       │    ESP32-S3-WROOM-1-N16R8  │
   ST7789T3 (SPI3) ◄──┤   16 MB Flash / 8 MB PSRAM  ├──► MicroSD FAT32 (SPI2)
   PCM5102A (I2S)  ◄──┤   FreeRTOS + ESP-IDF v5.3   ├──► USB-C (JTAG / TinyUSB MSC)
   ADC/GPIO Keys   ──►│   BLE NimBLE GATT v2.1      │
                       └─────────────┬──────────────┘
                                     │ I2C0 @ 100 kHz (SDA=8, SCL=9)
                       ┌─────────────┴──────────────┐
                       │                            │
             ┌─────────▼──────────┐       ┌─────────▼──────────┐
             │  DRV2605LDGSR      │       │  STM32F103C8T6     │
             │  Addr: 0x5A / 0x5B │       │  I2C2 Slave: 0x42  │
             │  Coin ERM Motor    │       │  PWR Btn / KEEP_ON │
             └────────────────────┘       └─────────┬──────────┘
                                                    │ I2C1 (PB6/PB7)
                                          ┌─────────▼──────────┐
                                          │  MAX17048 (0x36)   │
                                          │  Fuel Gauge        │
                                          └────────────────────┘
```

---

## 2. Subsystems

### 2.1 Shared I2C Bus & Haptic Driver (`rg_i2c.c`, `rg_haptic.c`)
- `I2C_NUM_0` (`SDA=GPIO8`, `SCL=GPIO9`, `100 kHz`, external `2.2 kΩ` pull-ups) is shared between the **STM32F103** bridge (`0x42`) and the **DRV2605L** haptic driver.
- A FreeRTOS mutex (`i2c_lock`) serializes access across `input_task`, `haptic_task`, and `system_monitor_task`.
- **Automatic `{0x5A, 0x5B}` Detection**: `drv2605_probe_status()` probes `0x5A` then `0x5B` silently using `rg_i2c_probe()`, validates the `chip ID` (`7` = DRV2605L, `3` = DRV2605), and supports a split-read fallback. If runtime reads fail (`drv2605_ensure_awake()`), the driver re-probes and restores persisted calibration/mode/library settings automatically.
- **Closed-Loop Coin ERM Profile**: `TS2200 Library C`, rated voltage `2.8 V` (`0x84`), clamp `3.8 V` (`0xB4`) on the `+5V` rail for crisp active braking.

### 2.2 Battery, USB Charge Detection & In-Game OSD (`rg_input.c`, `rg_display.c`, `rg_system.c`)
- The **STM32 (`0x42`)** exposes `REG_BATTERY (0x01)` (8 bytes protected by **CRC-8/SMBus**) carrying voltage, fractional SOC, and alert flags `0x04` (`FLAG_LOW_ALERT`), `0x20` (`FLAG_HW_ALRT_PIN`), `0x08` (`FLAG_CRITICAL_ALERT`), and `0x10` (`FLAG_SHUTDOWN_PENDING`).
- **Transient I2C Resilience**: up to 2 consecutive read failures are tolerated before clearing the cached battery state so the icon never flickers out on occasional bus contention.
- **USB-Driven Charging State**: because the STM32 `CRATE`-based charging bit lags after unplugging, `battery.charging` follows **`rg_system_usb_data_connected()`** exclusively (tracking `USB_SERIAL_JTAG.fram_num.sof_frame_index` under a dual-core `portMUX_TYPE` critical section, with a `250 ms` unplug timeout).
- **In-Game Battery OSD (`60×18` px)**: rendered directly in `draw_on_screen_display()`, FPS-independent and compatible with partial screen updates:
  - USB plug-in: cyan/emerald toast (`2.5 s`) + haptic click.
  - Low battery (`<= 10%` or `0x04`/`0x20`): red blink (`~0.9 s`) + `BUMP` haptic effect.
  - Critical battery (`<= 5%` or `0x08`): fast red pulse with gold `!XX%` + double-click haptic effect.
  - Deep-discharge cutoff (`0x10`): clean `rg_system_shutdown()` followed by `0xA5` written to `REG_CONTROL (0x02)`.
- **Launcher Status Bar (`rg_gui.c`)**: `20×9` icon vertically centered with the `%` readout (Astro 8-bit font), featuring a cyan border, emerald fill, and crisp `7×7` gold lightning bolt with dark halo while charging.

### 2.3 Input & ESP32-S3 ADC Watchdog Fix (`rg_input.c`)
- Digital action/volume buttons use `INPUT_PULLUP` active-LOW GPIOs; D-Pad, Start, Select, and Menu share 3 `ADC1` resistor ladders with 4-sample median filtering.
- **Watchdog Fix**: `adc_ll_rtc_reset()` runs on ESP32-S3 before the first `adc1_get_raw()` call to clear any wedged RTC SAR ADC FSM left over after a mid-conversion USB/SW reset.

### 2.4 Calibrated I2S Audio (`rg_audio.c`, `drivers/audio/i2s.c`)
- External `PCM5102A` DAC → `PAM8406` Class-D amplifier with a `36 dB` perceptual logarithmic volume curve (`RG_AUDIO_VOL_DB_RANGE`) and configurable headroom cap (`RG_AUDIO_MAX_VOLUME = 10%` to avoid clipping at 3.3 V).
- Bottom-right `60×20` volume OSD matching the active theme.

### 2.5 USB Drive Mode (`launcher/main/usb_msc.c`)
- Built on **TinyUSB (`esp_tinyusb` 1.7.6~2)** pinned via `launcher/dependencies.lock`.
- Compact `232×98` popup with fast partial SPI blit (`232×12`) for the progress bar so it stays smooth during transfers and displays `Do not unplug`.
- Sets the USB serial descriptor dynamically from `rg_system_get_serial()`.

### 2.6 BLE Companion v2.1 (`launcher/main/ble_companion.c`)
- Starts in `app_main()` **before** the boot animation and stays active across menus and modal dialogs (`rg_gui_set_dialog_tick_cb()`).
- **Strict FreeRTOS Thread-Safety**: `ble_worker_task` never calls UI APIs, `rg_system_switch_app`, `rg_system_sleep/restart/shutdown`, or `rg_settings_commit` directly; all mutating commands are queued behind a mutex and executed inside `retro_loop()` in `launcher/main/main.c`.
- Protocol specification: [ASTRO_MOBILE_PROTOCOL.md](ASTRO_MOBILE_PROTOCOL.md).

### 2.7 Synchronized `settings.json` & Composite Serial (`rg_settings.c`, `rg_system.c`)
- All non-`boot` namespaces sync bidirectionally to `/sd/retro-go/config/settings.json` (valid JSON without trailing NUL), while keeping `<namespace>.json` files for compatibility with emulator partitions.
- `rg_system_get_serial()` reads the unit NVS key (`astro/serial`) and dynamically appends the factory eFuse MAC (`esp_efuse_mac_get_default()`) as **`<NVS_ID>-<EFUSE_MAC_HEX>`**.

---

## 3. Python Asset Pipeline

| Script | Input | Generated Output |
| :--- | :--- | :--- |
| `tools/build_boot_assets.py` | `tools/boot_sprites.py` or `assets/boot_anim/sprites/*.png` | `launcher/main/boot_anim_assets.h`, `assets/boot_anim/preview_*.png`, `boot.wav` |
| `tools/build_console_logos.py` | Vector / bitmap definitions | `launcher/main/console_logos.h`, `assets/ui/preview_console_logos.png` |
| `tools/build_astro_font.py` | 8-bit bitmap font | `components/retro-go/fonts/Astro8bit.c`, `assets/ui/preview_font_astro.png` |
| `tools/build_ui_assets.py` | `tools/ui_sprites.py` | `launcher/main/ui_assets.h`, `components/retro-go/bitmaps/ui_buttons.h` |
| `tools/build_hourglass.py` | Hourglass sprite | `components/retro-go/bitmaps/image_hourglass.h` |

---

## 4. CI/CD & Automated Releases

- **CI (`.github/workflows/ci.yml`)**: on every push to `master` or PR, checks Python syntax (`astro_studio.py`, `rg_tool.py`, `tools/mkfw.py`, `tools/build_boot_assets.py`), builds `astro-go_*.img` inside `espressif/idf:v5.3`, and uploads the firmware artifact.
- **Release (`.github/workflows/release.yml`)**: on every `v*` tag push, builds the full image, generates `SHA256SUMS.txt`, marks `-nightly`/`-alpha`/`-beta`/`-rc` tags as pre-releases, and publishes the GitHub Release automatically.
