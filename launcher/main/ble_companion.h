#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <rg_system.h>

#define BLE_COMPANION_DEVICE_NAME "Astro-Go"

typedef enum {
    BLE_POWER_NONE = 0,
    BLE_POWER_SLEEP,
    BLE_POWER_REBOOT,
    BLE_POWER_OFF,
} ble_power_action_t;

typedef struct {
    bool valid;
    char path[RG_PATH_MAX + 1];
    bool resume;
    int slot;
} ble_launch_req_t;

void ble_companion_init(void);
void ble_companion_set_enabled(bool enabled);
bool ble_companion_is_enabled(void);
bool ble_companion_is_connected(void);
bool ble_companion_is_busy(void);
void ble_companion_get_mac_str(char *buf, size_t size);
void ble_companion_set_sd_locked(bool locked);
bool ble_companion_consume_dirty(void);

// Thread-safe v2.1 action polling (call from retro_loop() on main UI thread)
uint32_t ble_companion_consume_keys(void);
ble_power_action_t ble_companion_consume_power(void);
bool ble_companion_consume_launch(ble_launch_req_t *out);
bool ble_companion_has_pending_action(void);
bool ble_companion_consume_redraw(void);
void ble_companion_process_ui_requests(void);
