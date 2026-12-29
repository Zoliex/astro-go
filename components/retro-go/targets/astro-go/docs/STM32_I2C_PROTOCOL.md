# STM32F103C8T6 ↔ ESP32-S3 I2C Protocol (Astro-Go V2.1.0)

This document defines the I2C register protocol used by the **Astro-Go** firmware (`RG_BATTERY_DRIVER = 3`) to read battery telemetry and send power commands to the **STM32F103C8T6** co-microcontroller, which polls the **MAX17048** fuel gauge.

---

## 1. Hardware Bus

| Parameter | Value |
| :--- | :--- |
| **Master** | ESP32-S3 (`I2C_NUM_0`) — `SDA = GPIO8`, `SCL = GPIO9` |
| **STM32 Slave** | STM32F103C8T6 (`I2C2`) — `SDA = PB11`, `SCL = PB10` |
| **Clock Speed** | **100 kHz** (`RG_I2C_FREQ_HZ = 100000`, recommended with STM32F103 clock stretching) |
| **Pull-ups** | External 2.2 kΩ to `+3.3V_LOGIC` (`R1`, `R2`) |
| **7-bit STM32 Address** | **`0x42`** (`RG_STM32_I2C_ADDR`) |
| **Other Shared Device** | `DRV2605L` haptic driver at **`0x5A`** (ESP32 auto-detects `{0x5A, 0x5B}`) |
| **Separate Battery Bus** | STM32 `I2C1` (`PB6/PB7`) ↔ `MAX17048` at **`0x36`** |
| **Polling Period (ESP32)** | Every **2 seconds** (`input_task`) |
| **I2C Timeout (ESP32)** | 50 ms (quiet retries while STM32 is unavailable) |

---

## 2. Register Map (Slave `0x42`)

| Register | Access | Size | Description |
| :--- | :--- | :--- | :--- |
| **`0x00`** | **R** | **4 bytes** | **STM32 firmware info (`RG_STM32_REG_INFO`)**: `[0xA5, proto_ver, fw_ver, crc8]` |
| **`0x01`** | **R** | **8 bytes** | **Battery status frame (`RG_STM32_REG_BATTERY`)** |
| **`0x02`** | **R/W** | **1 byte** | **Control / events (`RG_STM32_REG_CONTROL`)** |
| **`0x03`** | **R/W** | **1 byte** | **SOC alert threshold (`RG_STM32_REG_ALERT_THRESH`)**, `1..32%` (default: `10`) |

### Register `0x00` — STM32 Firmware Info (4 bytes, read)

| Offset | Field | Value / Type | Description |
| :--- | :--- | :--- | :--- |
| `0` | `magic` | `0xA5` | Fixed frame header |
| `1` | `proto_ver` | `0x01` | I2C protocol version |
| `2` | `fw_ver` | `0x10` | STM32 firmware version (`v1.0`) |
| `3` | `crc8` | `uint8_t` | CRC-8/SMBus computed over bytes `0..2` |

### Register `0x02` — Control & Events (1 byte, read/write)

**Read** — active event bitmask:

| Bit | Mask | Name | Description |
| :--- | :--- | :--- | :--- |
| `0` | `0x01` | `EVT_LOW_BATT` | Low-battery alert active (with hysteresis) |
| `1` | `0x02` | `EVT_CRIT_BATT` | Critical-battery alert active (≤ 5% or ≤ 3.30 V) |
| `2` | `0x04` | `EVT_SHUTDOWN_PENDING` | Sustained deep discharge: clean shutdown requested |
| `3` | `0x08` | `EVT_MAX17048_VL` | MAX17048 hardware `VL` (Voltage Low) flag |
| `4` | `0x10` | `EVT_MAX17048_HD` | MAX17048 hardware `HD` (SOC Low / `ATHD`) flag |
| `5` | `0x20` | `EVT_BTN_PWR_PRESSED` | Power button pressed (shutdown in progress) |
| `6..7` | `0xC0` | `RESERVED` | `0` |

**Write** — commands executed in the STM32 main loop:

| Value | Name | Action |
| :--- | :--- | :--- |
| `0x01` | `RG_STM32_CMD_ACK_ALERT` | Clears the MAX17048 hardware alert (`STATUS` + `CONFIG.ALRT`) |
| `0xA5` | `RG_STM32_CMD_POWER_OFF` | Clean power-off: 150 ms delay then `KEEP_ON = LOW` |

### Register `0x03` — SOC Alert Threshold (1 byte, read/write)

- Valid range: **`1` to `32%`** (out-of-range writes ignored).
- Boot default: **`10%`**.
- Updates MAX17048 hardware `CONFIG.ATHD = 32 - threshold`.

### I2C Transaction Sequence (Battery Read)
1. **START**
2. Write `0x42 << 1 | 0` (`0x84`) → ACK
3. Write `0x01` (select battery register) → ACK
4. **REPEATED START**
5. Write `0x42 << 1 | 1` (`0x85`) → ACK
6. Read **8 bytes** (`data[0] .. data[7]`), **NACK** last byte
7. **STOP**

---

## 3. Implementing an I2C Slave Register Manually

An I2C register is simply a **1-byte index** (`0x00`, `0x01`, `0x02`, ...) mapped to a **variable or byte array in RAM** inside the STM32:

```text
ESP32-S3 (Master)                         STM32F103 (Slave 0x42)
-----------------                         ----------------------
1. Write 1 byte: [0x01]           ----->  Stores current_reg = 0x01

2. Read 8 bytes                   ----->  Checks current_reg (0x01)
   Receives [b0 b1 b2 b3 b4 b5 b6 b7] <-- Returns battery_frame[0..7]
```

### The 4 Building Blocks
1. **`volatile uint8_t current_reg`**: stores the last register index written by the ESP32.
2. **RAM buffer per register**: e.g. `uint8_t battery_frame[8]` for `0x01`, updated in the main loop (`loop()` / `while (1)`), **never** inside the I2C ISR.
3. **RX callback (`onReceive`)**: first byte sets `current_reg`; any following byte is the value written to that register (e.g. `0x02` or `0x03`).
4. **TX callback (`onRequest`)**: `switch (current_reg)` returns the matching byte buffer (or `0x00` for unknown registers).

### Golden Rules
1. **Keep ISRs fast**: no `delay()`, no `Serial.print()`, and **no MAX17048 I2C reads** inside callbacks. The ESP32 timeout is **50 ms**.
2. **Atomic frame updates**: build the new frame and CRC in a local `tmp[8]` array, then copy into `battery_frame[8]` with interrupts briefly disabled.
3. **Keep `TRIG_HAPTIC` (`PA2`) inactive**: the ESP32-S3 drives the `DRV2605L` directly over I2C (`0x5A` with automatic fallback to `0x5B`). Configure `PA2` as **`INPUT_PULLDOWN`** (or `OUTPUT LOW`) to avoid a floating `IN/TRIG` pin.

---

## 4. Battery Frame Format — Register `0x01` (8 bytes)

| Offset | Field | Type | Description |
| :--- | :--- | :--- | :--- |
| `0` | `magic` | `uint8_t` | Fixed header byte: **`0xA5`** |
| `1` | `version` | `uint8_t` | Protocol version: **`0x01`** |
| `2` | `flags` | `uint8_t` | Status bitmask (below) |
| `3` | `soc_int` | `uint8_t` | Integer state of charge (`0..100`) |
| `4` | `vbat_mv_lo` | `uint8_t` | Battery voltage in **mV**, low byte (**little-endian**) |
| `5` | `vbat_mv_hi` | `uint8_t` | Battery voltage in **mV**, high byte (**little-endian**) |
| `6` | `soc_frac` | `uint8_t` | Fractional SOC (`1/256%`, e.g. `0x80` = `0.5%`) |
| `7` | `crc8` | `uint8_t` | **CRC-8/SMBus** computed over bytes `0..6` |

### `flags` Bitmask (offset `2`)

| Bit | Mask | Name | Description |
| :--- | :--- | :--- | :--- |
| `0` | `0x01` | `PRESENT` | `1` = battery present / valid MAX17048 reading |
| `1` | `0x02` | `CHARGING` | `1` = STM32 `CRATE` charging flag (ignored by ESP32-S3 v1.0.0 in favor of instant USB detection) |
| `2` | `0x04` | `LOW_ALERT` | `1` = low battery (SOC ≤ threshold, `Vbat ≤ 3.45 V`, or `BATT_ALRT` active) |
| `3` | `0x08` | `CRITICAL_ALERT` | `1` = critical battery (SOC ≤ 5% or `Vbat ≤ 3.30 V`) |
| `4` | `0x10` | `SHUTDOWN_PENDING` | `1` = sustained deep discharge; clean ESP32 shutdown requested |
| `5` | `0x20` | `HW_ALRT_PIN` | `1` = hardware `BATT_ALRT` pin (`PB12`, active LOW) asserted |
| `6..7` | `0xC0` | `RESERVED` | Must be `0` |

### ESP32-S3 Validation & Charging Behavior
Frames are rejected if `data[0] != 0xA5`, `data[1] != 0x01`, `data[3] > 100`, or `crc8_smbus(data, 7) != data[7]`.

> **Charging detection (Astro-Go v1.0.0)**: on the ESP32-S3, `battery.charging` follows **live USB connection detection** (`rg_system_usb_data_connected()`, `250 ms` unplug timeout) exclusively, avoiding `CRATE` latency when unplugging the USB cable. Low/critical/shutdown alerts are suppressed while USB is connected.
>
> **UI & In-Game OSD**: while charging, the status-bar icon uses a **cyan border**, **emerald fill**, and **gold lightning bolt**. In games, an alert OSD flashes at the top-right when `low_alert` (`<= 10%` or `0x04`/`0x20`) or `critical_alert` (`<= 5%` or `0x08`) triggers, accompanied by haptic feedback. On `shutdown_pending` (`0x10`), the ESP32 saves state, unmounts SD, and writes `0xA5` to `REG_CONTROL (0x02)`.

### Safety Cutoff Policy (STM32)
- Deep-discharge condition: not charging and (`Vbat ≤ 3.15 V` or [`SOC ≤ 1%` and `Vbat ≤ 3.25 V`]).
- **2 consecutive ticks (~4 s)**: sets `SHUTDOWN_PENDING = 1` for a clean ESP32 shutdown.
- **5 consecutive ticks (~10 s)**: hardware fail-safe power cut (`KEEP_ON = LOW`) even if ESP32 is unresponsive.

---

## 5. CRC-8/SMBus Specification & Test Vector

- **Polynomial**: `0x07` ($x^8 + x^2 + x + 1$)
- **Initial value**: `0x00`
- **Reflect in / out**: `false` / `false` (MSB-first)
- **Final XOR**: `0x00`

```c
static uint8_t crc8_smbus(const uint8_t *data, size_t len)
{
    uint8_t crc = 0x00;
    for (size_t i = 0; i < len; ++i)
    {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b)
            crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x07) : (uint8_t)(crc << 1);
    }
    return crc;
}
```

### Verified Reference Frame (`3.850 V`, `74.5%`, `PRESENT | CHARGING`)
```text
A5 01 03 4A 0A 0F 80 C4
```
- `0xA5`: magic
- `0x01`: protocol v1
- `0x03`: `PRESENT (0x01) | CHARGING (0x02)`
- `0x4A`: `74%`
- `0x0A 0x0F`: `0x0F0A = 3850 mV`
- `0x80`: `128 / 256 = 0.5%`
- `0xC4`: exact CRC-8/SMBus over bytes `0..6`
