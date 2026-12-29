#include "ble_companion.h"

#include <rg_system.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <cJSON.h>

#include "applications.h"
#include "bookmarks.h"
#include "boot_anim.h"
#include "gui.h"

#define SETTING_BT_ENABLED "Bluetooth"

#if defined(ESP_PLATFORM) && defined(CONFIG_BT_NIMBLE_ENABLED)

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <nvs_flash.h>

#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

// 128-bit UUIDs (little-endian order for NimBLE):
// Service: a5740001-6f0b-4c9a-9d1e-415354524f47
// STATUS : a5740002-6f0b-4c9a-9d1e-415354524f47
// CTRL   : a5740003-6f0b-4c9a-9d1e-415354524f47
// DATA   : a5740004-6f0b-4c9a-9d1e-415354524f47
static const ble_uuid128_t s_svc_uuid = BLE_UUID128_INIT(
    0x47, 0x4f, 0x52, 0x54, 0x53, 0x41, 0x1e, 0x9d,
    0x9a, 0x4c, 0x0b, 0x6f, 0x01, 0x00, 0x74, 0xa5);

static const ble_uuid128_t s_chr_status_uuid = BLE_UUID128_INIT(
    0x47, 0x4f, 0x52, 0x54, 0x53, 0x41, 0x1e, 0x9d,
    0x9a, 0x4c, 0x0b, 0x6f, 0x02, 0x00, 0x74, 0xa5);

static const ble_uuid128_t s_chr_ctrl_uuid = BLE_UUID128_INIT(
    0x47, 0x4f, 0x52, 0x54, 0x53, 0x41, 0x1e, 0x9d,
    0x9a, 0x4c, 0x0b, 0x6f, 0x03, 0x00, 0x74, 0xa5);

static const ble_uuid128_t s_chr_data_uuid = BLE_UUID128_INIT(
    0x47, 0x4f, 0x52, 0x54, 0x53, 0x41, 0x1e, 0x9d,
    0x9a, 0x4c, 0x0b, 0x6f, 0x04, 0x00, 0x74, 0xa5);

#define BLE_QUEUE_LEN       24
#define BLE_MAX_PKT_LEN     520
#define BLE_CTRL_BUF_LEN    1024
#define BLE_PUT_BUF_LEN     4096
#define BLE_ACK_INTERVAL    16
#define BLE_KEY_RING_LEN    16
#define BLE_STREAM_WINDOW   16
#define BLE_ACTION_DELAY_US 150000LL

typedef enum {
    BLE_MSG_CTRL = 1,
    BLE_MSG_DATA,
    BLE_MSG_DISCONNECT,
    BLE_MSG_REFRESH_FREE,
} ble_msg_type_t;

typedef struct {
    ble_msg_type_t type;
    uint16_t len;
    uint8_t *buf;
} ble_msg_t;

typedef enum {
    BLE_UI_REQ_NONE = 0,
    BLE_UI_REQ_SET_SETTINGS,
    BLE_UI_REQ_FAV_SET,
    BLE_UI_REQ_SYNC_CONFIG,
} ble_ui_req_type_t;

typedef struct {
    bool has_vol, has_mute, has_bright, has_theme, has_boot_anim;
    bool has_preview, has_lang, has_scroll, has_start_screen, has_startup;
    bool has_hide_empty_home, has_hide_empty_lists;
    bool has_show_battery_pct, has_haptic_mode, has_haptic_style;
    int vol;
    bool mute;
    int bright;
    int theme;
    int boot_anim;
    int preview;
    int lang;
    int scroll;
    int start_screen;
    int startup;
    bool hide_empty_home;
    bool hide_empty_lists;
    bool show_battery_pct;
    int haptic_mode;
    int haptic_style;
} ble_settings_patch_t;

static uint8_t s_own_addr_type = BLE_OWN_ADDR_PUBLIC;
static uint8_t s_mac_addr[6] = {0};
static char s_mac_str[20] = "00:00:00:00:00:00";

static uint16_t s_status_handle = 0;
static uint16_t s_ctrl_handle = 0;
static uint16_t s_data_handle = 0;

static volatile bool s_stack_started = false;
static volatile bool s_stack_synced = false;
static volatile bool s_enabled = false;
static volatile bool s_connected = false;
static volatile bool s_sd_locked = false;
static volatile bool s_dirty = false;
static volatile bool s_redraw_dirty = false;
static volatile uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static volatile uint16_t s_conn_mtu = 23;
static volatile bool s_sub_status = false;
static volatile bool s_sub_ctrl = false;
static volatile bool s_sub_data = false;
static volatile uint32_t s_cached_free_mb = 0;
static volatile uint32_t s_cached_total_mb = 0;

static QueueHandle_t s_queue = NULL;
static SemaphoreHandle_t s_io_mutex = NULL;
static SemaphoreHandle_t s_ui_mutex = NULL;
static SemaphoreHandle_t s_ui_req_done = NULL;
static TaskHandle_t s_worker_task = NULL;

// Thread-safe deferred actions consumed by retro_loop()
static uint32_t s_key_ring[BLE_KEY_RING_LEN];
static uint8_t s_key_head = 0;
static uint8_t s_key_tail = 0;

static ble_power_action_t s_pending_power = BLE_POWER_NONE;
static int64_t s_pending_power_at = 0;

static ble_launch_req_t s_pending_launch = {0};
static int64_t s_pending_launch_at = 0;

static ble_ui_req_type_t s_ui_req_type = BLE_UI_REQ_NONE;
static ble_settings_patch_t s_ui_settings_patch = {0};
static char s_ui_fav_path[RG_PATH_MAX + 1] = {0};
static bool s_ui_fav_val = false;
static bool s_ui_req_ok = false;

// Worker-owned protocol state
static char s_ctrl_rx[BLE_CTRL_BUF_LEN];
static size_t s_ctrl_rx_len = 0;

static FILE *s_put_fp = NULL;
static char s_put_path[RG_PATH_MAX + 1] = {0};
static uint8_t *s_put_buf = NULL;
static size_t s_put_buf_len = 0;
static uint32_t s_put_expected_size = 0;
static uint32_t s_put_received = 0;
static uint32_t s_put_crc = 0;
static uint16_t s_put_expected_seq = 0;
static uint16_t s_put_pkt_since_ack = 0;

static FILE *s_get_fp = NULL;
static uint32_t s_get_size = 0;
static uint16_t s_get_seq = 0;

// Worker-owned streaming download state (v2.1 get_stream / get_ack)
static bool s_stream_active = false;
static uint32_t s_stream_offset = 0;
static uint32_t s_stream_remaining = 0;
static uint16_t s_stream_chunk = 240;
static uint16_t s_stream_seq = 0;
static int s_stream_window_left = 0;
static int64_t s_stream_ack_deadline = 0;

static int ble_gap_event(struct ble_gap_event *event, void *arg);
static void ble_start_advertising(void);
static void ble_stop_advertising(void);
static void ble_update_sys_state(void);

static bool is_safe_sd_path(const char *path)
{
    if (!path || !path[0])
        return false;
    const size_t root_len = strlen(RG_STORAGE_ROOT);
    if (strncmp(path, RG_STORAGE_ROOT, root_len) != 0)
        return false;
    if (path[root_len] != '/' && path[root_len] != '\0')
        return false;
    if (strstr(path, "..") != NULL)
        return false;
    return true;
}

static int clamp_int(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static void ble_update_sys_state(void)
{
    if (!s_enabled)
        rg_system_set_bt_state(RG_BT_OFF);
    else if (s_connected)
        rg_system_set_bt_state(RG_BT_CONNECTED);
    else if (s_stack_synced)
        rg_system_set_bt_state(RG_BT_ADVERTISING);
    else
        rg_system_set_bt_state(RG_BT_OFF);
}

static uint16_t effective_chunk_size(void)
{
    int mtu = (int)s_conn_mtu;
    int chunk = mtu - 5; // 3B ATT notify header + 2B seq header
    if (chunk < 16)
        chunk = 16;
    if (chunk > 500)
        chunk = 500;
    return (uint16_t)chunk;
}

static void format_status_json(char *out, size_t out_sz)
{
    const rg_app_t *app = rg_system_get_app();
    rg_battery_t batt = rg_input_read_battery();
    int pct = batt.present ? (int)(batt.level + 0.5f) : 0;
    int mv = batt.present ? (int)(batt.volts * 1000.0f + 0.5f) : 0;
    int chg = (batt.present && batt.charging) ? 1 : 0;
    bool sd_ok = !s_sd_locked && rg_storage_ready();

    snprintf(out, out_sz,
             "{\"device\":\"%s\",\"ver\":\"%s\",\"serial\":\"%s\",\"proto\":\"2.1\","
             "\"batt\":{\"ok\":%s,\"pct\":%d,\"mv\":%d,\"chg\":%d},"
             "\"sd\":{\"ok\":%s,\"free_mb\":%u,\"total_mb\":%u},"
             "\"mtu\":%u,"
             "\"sys\":{\"vol\":%d,\"mute\":%s,\"bright\":%d,\"theme\":%d,\"usb\":%s}}",
             RG_TARGET_NAME,
             (app && app->version) ? app->version : "unknown",
             rg_system_get_serial(),
             batt.present ? "true" : "false", pct, mv, chg,
             sd_ok ? "true" : "false",
             (unsigned)s_cached_free_mb,
             (unsigned)s_cached_total_mb,
             (unsigned)s_conn_mtu,
             rg_audio_get_volume(),
             rg_audio_get_mute() ? "true" : "false",
             (int)rg_display_get_backlight(),
             gui.color_theme,
             s_sd_locked ? "true" : "false");
}

static cJSON *build_settings_json(const char *cmd_name)
{
    cJSON *res = cJSON_CreateObject();
    if (!res)
        return NULL;
    cJSON_AddBoolToObject(res, "ok", true);
    cJSON_AddStringToObject(res, "cmd", cmd_name);
    cJSON_AddNumberToObject(res, "vol", rg_audio_get_volume());
    cJSON_AddBoolToObject(res, "mute", rg_audio_get_mute());
    cJSON_AddNumberToObject(res, "bright", (int)rg_display_get_backlight());
    cJSON_AddNumberToObject(res, "theme", gui.color_theme);
    cJSON *themes = cJSON_AddArrayToObject(res, "themes");
    for (int i = 0; i < 4; ++i)
        cJSON_AddItemToArray(themes, cJSON_CreateString(gui_get_theme_label(i)));
    cJSON_AddNumberToObject(res, "boot_anim", (int)boot_anim_get_mode());
    cJSON_AddNumberToObject(res, "preview", gui.show_preview);
    cJSON_AddNumberToObject(res, "lang", rg_localization_get_language_id());
    cJSON_AddNumberToObject(res, "scroll", gui.scroll_mode);
    cJSON_AddNumberToObject(res, "start_screen", gui.start_screen);
    cJSON_AddNumberToObject(res, "startup", gui.startup_mode);
    cJSON_AddBoolToObject(res, "hide_empty_home", gui.hide_empty_home);
    cJSON_AddBoolToObject(res, "hide_empty_lists", gui.hide_empty_lists);
    cJSON_AddBoolToObject(res, "show_battery_pct", rg_gui_get_show_battery_pct());
    cJSON_AddNumberToObject(res, "haptic_mode", (int)rg_haptic_get_mode());
    cJSON_AddNumberToObject(res, "haptic_style", (int)rg_haptic_get_style());
    cJSON_AddBoolToObject(res, "haptic_ok", rg_haptic_is_available());
    return res;
}

static bool ble_notify_bytes(uint16_t val_handle, const uint8_t *data, size_t len)
{
    if (!s_connected || s_conn_handle == BLE_HS_CONN_HANDLE_NONE)
        return false;

    int max_payload = (int)s_conn_mtu - 3;
    if (max_payload < 20)
        max_payload = 20;

    size_t off = 0;
    while (off < len)
    {
        if (!s_connected || s_conn_handle == BLE_HS_CONN_HANDLE_NONE)
            return false;

        size_t part = len - off;
        if (part > (size_t)max_payload)
            part = (size_t)max_payload;

        int rc = BLE_HS_ENOMEM;
        for (int tries = 0; tries < 10; ++tries)
        {
            struct os_mbuf *om = ble_hs_mbuf_from_flat(data + off, (uint16_t)part);
            if (!om)
            {
                vTaskDelay(pdMS_TO_TICKS(10));
                continue;
            }
            rc = ble_gatts_notify_custom(s_conn_handle, val_handle, om);
            if (rc == 0)
                break;
            if (rc != BLE_HS_ENOMEM && rc != BLE_HS_EBUSY)
                break;
            vTaskDelay(pdMS_TO_TICKS(12));
        }

        if (rc != 0)
            return false;

        off += part;
    }
    return true;
}

static void ble_send_ctrl_text(const char *json)
{
    if (!s_sub_ctrl || !json)
        return;
    size_t len = strlen(json);
    if (len == 0)
        return;
    ble_notify_bytes(s_ctrl_handle, (const uint8_t *)json, len);
    if (json[len - 1] != '\n')
        ble_notify_bytes(s_ctrl_handle, (const uint8_t *)"\n", 1);
}

static void ble_send_ctrl_json(cJSON *root)
{
    if (!root)
        return;
    char *text = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (text)
    {
        ble_send_ctrl_text(text);
        free(text);
    }
}

static void ble_send_error(const char *cmd, const char *err)
{
    cJSON *r = cJSON_CreateObject();
    if (!r)
        return;
    cJSON_AddBoolToObject(r, "ok", false);
    if (cmd)
        cJSON_AddStringToObject(r, "cmd", cmd);
    cJSON_AddStringToObject(r, "err", err ? err : "error");
    ble_send_ctrl_json(r);
}

static void refresh_free_space(void)
{
    if (s_sd_locked || s_put_fp || s_get_fp || !rg_storage_ready())
        return;
    int64_t fb = rg_storage_get_free_space(RG_STORAGE_ROOT);
    if (fb >= 0)
        s_cached_free_mb = (uint32_t)(fb / (1024LL * 1024LL));
    int64_t tb = rg_storage_get_total_space(RG_STORAGE_ROOT);
    if (tb >= 0)
        s_cached_total_mb = (uint32_t)(tb / (1024LL * 1024LL));
}

static void put_close_locked(bool remove_file)
{
    if (s_put_fp)
    {
        fclose(s_put_fp);
        s_put_fp = NULL;
    }
    s_put_buf_len = 0;
    if (remove_file && s_put_path[0])
        remove(s_put_path);
    s_put_path[0] = 0;
    s_put_expected_size = 0;
    s_put_received = 0;
    s_put_crc = 0;
    s_put_expected_seq = 0;
    s_put_pkt_since_ack = 0;
}

static void get_close_locked(void)
{
    s_stream_active = false;
    s_stream_remaining = 0;
    s_stream_window_left = 0;
    if (s_get_fp)
    {
        fclose(s_get_fp);
        s_get_fp = NULL;
    }
    s_get_size = 0;
    s_get_seq = 0;
}

static bool put_flush_locked(void)
{
    if (!s_put_fp)
        return false;
    if (s_put_buf_len == 0)
        return true;
    size_t w = fwrite(s_put_buf, 1, s_put_buf_len, s_put_fp);
    if (w != s_put_buf_len)
        return false;
    s_put_buf_len = 0;
    return true;
}

static bool dispatch_ui_request_wait(ble_ui_req_type_t type, uint32_t timeout_ms)
{
    if (!s_ui_req_done)
        return false;
    // Clear any stale signal
    xSemaphoreTake(s_ui_req_done, 0);

    xSemaphoreTake(s_ui_mutex, portMAX_DELAY);
    s_ui_req_ok = false;
    s_ui_req_type = type;
    xSemaphoreGive(s_ui_mutex);

    if (xSemaphoreTake(s_ui_req_done, pdMS_TO_TICKS(timeout_ms)) == pdTRUE)
        return s_ui_req_ok;

    // Timed out (e.g., UI blocked in modal dialog): clear pending request safely
    xSemaphoreTake(s_ui_mutex, portMAX_DELAY);
    if (s_ui_req_type == type)
        s_ui_req_type = BLE_UI_REQ_NONE;
    xSemaphoreGive(s_ui_mutex);
    return false;
}

static uint32_t map_key_name(const char *name)
{
    if (!name) return 0;
    if (strcmp(name, "up") == 0)       return RG_KEY_UP;
    if (strcmp(name, "down") == 0)     return RG_KEY_DOWN;
    if (strcmp(name, "left") == 0)     return RG_KEY_LEFT;
    if (strcmp(name, "right") == 0)    return RG_KEY_RIGHT;
    if (strcmp(name, "a") == 0)        return RG_KEY_A;
    if (strcmp(name, "b") == 0)        return RG_KEY_B;
    if (strcmp(name, "x") == 0)        return RG_KEY_X;
    if (strcmp(name, "y") == 0)        return RG_KEY_Y;
    if (strcmp(name, "l") == 0)        return RG_KEY_L;
    if (strcmp(name, "r") == 0)        return RG_KEY_R;
    if (strcmp(name, "start") == 0)    return RG_KEY_START;
    if (strcmp(name, "select") == 0)   return RG_KEY_SELECT;
    if (strcmp(name, "menu") == 0)     return RG_KEY_MENU;
    if (strcmp(name, "option") == 0)   return RG_KEY_OPTION;
    if (strcmp(name, "vol_up") == 0)   return RG_KEY_VOL_UP;
    if (strcmp(name, "vol_down") == 0) return RG_KEY_VOL_DOWN;
    return 0;
}

typedef struct {
    cJSON *arr;
    int offset;
    int limit;
    int idx;
    int total;
    bool files_only;
} paged_scan_ctx_t;

static int paged_scan_cb(const rg_scandir_t *entry, void *arg)
{
    paged_scan_ctx_t *ctx = (paged_scan_ctx_t *)arg;
    if (!entry || !entry->basename || entry->basename[0] == '.')
        return RG_SCANDIR_SKIP;
    if (ctx->files_only && !entry->is_file)
        return RG_SCANDIR_CONTINUE;

    int cur = ctx->idx++;
    ctx->total = ctx->idx;

    if (cur >= ctx->offset && cur < ctx->offset + ctx->limit)
    {
        cJSON *obj = cJSON_CreateObject();
        cJSON_AddStringToObject(obj, "n", entry->basename);
        cJSON_AddNumberToObject(obj, "s", (double)entry->size);
        cJSON_AddBoolToObject(obj, "d", entry->is_dir);
        cJSON_AddItemToArray(ctx->arr, obj);
    }
    return RG_SCANDIR_CONTINUE;
}

static int count_files_cb(const rg_scandir_t *entry, void *arg)
{
    int *cnt = (int *)arg;
    if (!entry || !entry->basename || entry->basename[0] == '.')
        return RG_SCANDIR_SKIP;
    if (entry->is_file)
        (*cnt)++;
    return RG_SCANDIR_CONTINUE;
}

static void handle_ctrl_command(const char *json_line)
{
    cJSON *req = cJSON_Parse(json_line);
    if (!req)
    {
        ble_send_error(NULL, "bad_json");
        return;
    }

    const char *cmd = cJSON_GetStringValue(cJSON_GetObjectItem(req, "cmd"));
    if (!cmd || !cmd[0])
    {
        cJSON_Delete(req);
        ble_send_error(NULL, "missing_cmd");
        return;
    }

    // Commands that do not require SD access
    if (strcmp(cmd, "status") == 0)
    {
        char sbuf[512];
        format_status_json(sbuf, sizeof(sbuf));
        ble_send_ctrl_text(sbuf);
        cJSON_Delete(req);
        return;
    }
    if (strcmp(cmd, "get_settings") == 0)
    {
        ble_send_ctrl_json(build_settings_json("get_settings"));
        cJSON_Delete(req);
        return;
    }
    if (strcmp(cmd, "set_settings") == 0)
    {
        ble_settings_patch_t patch = {0};
        cJSON *it;
        if (cJSON_IsNumber((it = cJSON_GetObjectItem(req, "vol"))))          { patch.has_vol = true; patch.vol = clamp_int(it->valueint, 0, 100); }
        if (cJSON_IsBool((it = cJSON_GetObjectItem(req, "mute"))))           { patch.has_mute = true; patch.mute = cJSON_IsTrue(it); }
        if (cJSON_IsNumber((it = cJSON_GetObjectItem(req, "bright"))))       { patch.has_bright = true; patch.bright = clamp_int(it->valueint, 1, 100); }
        if (cJSON_IsNumber((it = cJSON_GetObjectItem(req, "theme"))))        { patch.has_theme = true; patch.theme = clamp_int(it->valueint, 0, 3); }
        if (cJSON_IsNumber((it = cJSON_GetObjectItem(req, "boot_anim"))))    { patch.has_boot_anim = true; patch.boot_anim = clamp_int(it->valueint, 0, BOOT_ANIM_MODE_COUNT - 1); }
        if (cJSON_IsNumber((it = cJSON_GetObjectItem(req, "preview"))))      { patch.has_preview = true; patch.preview = clamp_int(it->valueint, 0, PREVIEW_MODE_COUNT - 1); }
        if (cJSON_IsNumber((it = cJSON_GetObjectItem(req, "lang"))))         { patch.has_lang = true; patch.lang = clamp_int(it->valueint, 0, RG_LANG_MAX - 1); }
        if (cJSON_IsNumber((it = cJSON_GetObjectItem(req, "scroll"))))       { patch.has_scroll = true; patch.scroll = clamp_int(it->valueint, 0, SCROLL_MODE_COUNT - 1); }
        if (cJSON_IsNumber((it = cJSON_GetObjectItem(req, "start_screen")))) { patch.has_start_screen = true; patch.start_screen = clamp_int(it->valueint, 0, START_SCREEN_COUNT - 1); }
        if (cJSON_IsNumber((it = cJSON_GetObjectItem(req, "startup"))))      { patch.has_startup = true; patch.startup = clamp_int(it->valueint, 0, 1); }
        if (cJSON_IsBool((it = cJSON_GetObjectItem(req, "hide_empty_home"))))  { patch.has_hide_empty_home = true; patch.hide_empty_home = cJSON_IsTrue(it); }
        if (cJSON_IsBool((it = cJSON_GetObjectItem(req, "hide_empty_lists")))) { patch.has_hide_empty_lists = true; patch.hide_empty_lists = cJSON_IsTrue(it); }
        if (cJSON_IsBool((it = cJSON_GetObjectItem(req, "show_battery_pct")))) { patch.has_show_battery_pct = true; patch.show_battery_pct = cJSON_IsTrue(it); }
        if (cJSON_IsNumber((it = cJSON_GetObjectItem(req, "haptic_mode"))))    { patch.has_haptic_mode = true; patch.haptic_mode = clamp_int(it->valueint, 0, RG_HAPTIC_MODE_COUNT - 1); }
        if (cJSON_IsNumber((it = cJSON_GetObjectItem(req, "haptic_style"))))   { patch.has_haptic_style = true; patch.haptic_style = clamp_int(it->valueint, 0, RG_HAPTIC_STYLE_COUNT - 1); }

        xSemaphoreTake(s_ui_mutex, portMAX_DELAY);
        s_ui_settings_patch = patch;
        xSemaphoreGive(s_ui_mutex);

        dispatch_ui_request_wait(BLE_UI_REQ_SET_SETTINGS, 450);
        ble_send_ctrl_json(build_settings_json("set_settings"));
        cJSON_Delete(req);
        return;
    }
    if (strcmp(cmd, "power") == 0)
    {
        const char *action = cJSON_GetStringValue(cJSON_GetObjectItem(req, "action"));
        ble_power_action_t pact = BLE_POWER_NONE;
        if (action && strcmp(action, "sleep") == 0)         pact = BLE_POWER_SLEEP;
        else if (action && strcmp(action, "reboot") == 0)   pact = BLE_POWER_REBOOT;
        else if (action && strcmp(action, "poweroff") == 0) pact = BLE_POWER_OFF;

        if (pact == BLE_POWER_NONE)
        {
            ble_send_error(cmd, "bad_action");
            cJSON_Delete(req);
            return;
        }

        cJSON *res = cJSON_CreateObject();
        cJSON_AddBoolToObject(res, "ok", true);
        cJSON_AddStringToObject(res, "cmd", "power");
        cJSON_AddStringToObject(res, "action", action);
        ble_send_ctrl_json(res);

        xSemaphoreTake(s_ui_mutex, portMAX_DELAY);
        s_pending_power = pact;
        s_pending_power_at = rg_system_timer() + BLE_ACTION_DELAY_US;
        xSemaphoreGive(s_ui_mutex);

        cJSON_Delete(req);
        return;
    }
    if (strcmp(cmd, "input") == 0)
    {
        const char *key_name = cJSON_GetStringValue(cJSON_GetObjectItem(req, "key"));
        uint32_t key_mask = map_key_name(key_name);
        if (key_mask == 0)
        {
            ble_send_error(cmd, "bad_key");
            cJSON_Delete(req);
            return;
        }

        xSemaphoreTake(s_ui_mutex, portMAX_DELAY);
        uint8_t next_head = (uint8_t)((s_key_head + 1) % BLE_KEY_RING_LEN);
        if (next_head != s_key_tail)
        {
            s_key_ring[s_key_head] = key_mask;
            s_key_head = next_head;
        }
        xSemaphoreGive(s_ui_mutex);

        cJSON *res = cJSON_CreateObject();
        cJSON_AddBoolToObject(res, "ok", true);
        cJSON_AddStringToObject(res, "cmd", "input");
        cJSON_AddStringToObject(res, "key", key_name);
        ble_send_ctrl_json(res);

        cJSON_Delete(req);
        return;
    }
    if (strcmp(cmd, "get_ack") == 0)
    {
        if (s_stream_active)
        {
            s_stream_window_left = BLE_STREAM_WINDOW;
            s_stream_ack_deadline = rg_system_timer() + 15000000LL;
        }
        cJSON_Delete(req);
        return;
    }

    // SD-dependent commands
    if (s_sd_locked)
    {
        cJSON_Delete(req);
        ble_send_error(cmd, "sd_locked_usb");
        return;
    }

    if (!rg_storage_ready())
    {
        cJSON_Delete(req);
        ble_send_error(cmd, "sd_not_ready");
        return;
    }

    if (strcmp(cmd, "consoles") == 0)
    {
        bool include_empty = cJSON_IsTrue(cJSON_GetObjectItem(req, "include_empty"));
        cJSON *res = cJSON_CreateObject();
        cJSON_AddBoolToObject(res, "ok", true);
        cJSON_AddStringToObject(res, "cmd", "consoles");
        cJSON *arr = cJSON_AddArrayToObject(res, "list");

        xSemaphoreTake(s_io_mutex, portMAX_DELAY);
        for (size_t i = 0; i < gui.tabs_count; ++i)
        {
            tab_t *tab = gui.tabs[i];
            if (!tab)
                continue;
            if (strcasecmp(tab->name, "all") == 0 ||
                strcasecmp(tab->name, "favorite") == 0 ||
                strcasecmp(tab->name, "recent") == 0 ||
                strcasecmp(tab->name, "settings") == 0)
                continue;

            char folder[RG_PATH_MAX];
            snprintf(folder, sizeof(folder), "%s/%s", RG_BASE_PATH_ROMS, tab->name);
            bool exists = rg_storage_exists(folder);
            if (!exists && !include_empty)
                continue;

            int file_count = 0;
            if (exists)
                rg_storage_scandir(folder, count_files_cb, &file_count, 0);

            cJSON *jc = cJSON_CreateObject();
            cJSON_AddStringToObject(jc, "id", tab->name);
            cJSON_AddStringToObject(jc, "name", tab->desc);
            cJSON_AddStringToObject(jc, "folder", folder);
            cJSON_AddNumberToObject(jc, "count", file_count);
            cJSON_AddItemToArray(arr, jc);
        }
        xSemaphoreGive(s_io_mutex);
        ble_send_ctrl_json(res);
    }
    else if (strcmp(cmd, "games") == 0)
    {
        const char *sys = cJSON_GetStringValue(cJSON_GetObjectItem(req, "sys"));
        if (!sys || !sys[0] || strstr(sys, "..") || strchr(sys, '/'))
        {
            ble_send_error(cmd, "bad_sys");
            cJSON_Delete(req);
            return;
        }
        cJSON *joff = cJSON_GetObjectItem(req, "offset");
        cJSON *jlim = cJSON_GetObjectItem(req, "limit");
        int offset = cJSON_IsNumber(joff) ? RG_MAX(0, joff->valueint) : 0;
        int limit = cJSON_IsNumber(jlim) ? jlim->valueint : 40;
        if (limit < 1) limit = 1;
        if (limit > 100) limit = 100;

        char folder[RG_PATH_MAX];
        snprintf(folder, sizeof(folder), "%s/%s", RG_BASE_PATH_ROMS, sys);

        cJSON *res = cJSON_CreateObject();
        cJSON_AddStringToObject(res, "cmd", "games");
        cJSON_AddStringToObject(res, "sys", sys);
        cJSON_AddNumberToObject(res, "offset", offset);
        cJSON *arr = cJSON_AddArrayToObject(res, "items");
        paged_scan_ctx_t ctx = {.arr = arr, .offset = offset, .limit = limit, .files_only = true};

        xSemaphoreTake(s_io_mutex, portMAX_DELAY);
        bool ok = rg_storage_scandir(folder, paged_scan_cb, &ctx, RG_SCANDIR_SORT | RG_SCANDIR_STAT);
        xSemaphoreGive(s_io_mutex);

        cJSON_AddBoolToObject(res, "ok", ok);
        cJSON_AddNumberToObject(res, "total", ctx.total);
        ble_send_ctrl_json(res);
    }
    else if (strcmp(cmd, "ls") == 0)
    {
        const char *path = cJSON_GetStringValue(cJSON_GetObjectItem(req, "path"));
        if (!path || !path[0])
            path = RG_STORAGE_ROOT;
        if (!is_safe_sd_path(path))
        {
            ble_send_error(cmd, "bad_path");
            cJSON_Delete(req);
            return;
        }
        cJSON *joff = cJSON_GetObjectItem(req, "offset");
        cJSON *jlim = cJSON_GetObjectItem(req, "limit");
        int offset = cJSON_IsNumber(joff) ? RG_MAX(0, joff->valueint) : 0;
        int limit = cJSON_IsNumber(jlim) ? jlim->valueint : 40;
        if (limit < 1) limit = 1;
        if (limit > 100) limit = 100;

        cJSON *res = cJSON_CreateObject();
        cJSON_AddStringToObject(res, "cmd", "ls");
        cJSON_AddStringToObject(res, "path", path);
        cJSON_AddNumberToObject(res, "offset", offset);
        cJSON *arr = cJSON_AddArrayToObject(res, "items");
        paged_scan_ctx_t ctx = {.arr = arr, .offset = offset, .limit = limit, .files_only = false};

        xSemaphoreTake(s_io_mutex, portMAX_DELAY);
        bool ok = rg_storage_scandir(path, paged_scan_cb, &ctx, RG_SCANDIR_SORT | RG_SCANDIR_STAT);
        xSemaphoreGive(s_io_mutex);

        cJSON_AddBoolToObject(res, "ok", ok);
        cJSON_AddNumberToObject(res, "total", ctx.total);
        ble_send_ctrl_json(res);
    }
    else if (strcmp(cmd, "export_config") == 0)
    {
        bool meta_only = cJSON_IsTrue(cJSON_GetObjectItem(req, "meta_only"));
        dispatch_ui_request_wait(BLE_UI_REQ_SYNC_CONFIG, 450);

        const char *cfg_path = RG_BASE_PATH_CONFIG "/settings.json";
        char *cfg_data = NULL;
        size_t cfg_len = 0;

        xSemaphoreTake(s_io_mutex, portMAX_DELAY);
        bool read_ok = rg_storage_read_file(cfg_path, (void **)&cfg_data, &cfg_len, 0);
        xSemaphoreGive(s_io_mutex);

        if (!read_ok || !cfg_data)
        {
            free(cfg_data);
            ble_send_error(cmd, "read_failed");
        }
        else
        {
            const rg_app_t *app = rg_system_get_app();
            cJSON *res = cJSON_CreateObject();
            cJSON_AddBoolToObject(res, "ok", true);
            cJSON_AddStringToObject(res, "cmd", "export_config");
            cJSON_AddStringToObject(res, "path", cfg_path);
            cJSON_AddNumberToObject(res, "size", (double)cfg_len);
            cJSON_AddStringToObject(res, "serial", rg_system_get_serial());
            cJSON_AddStringToObject(res, "ver", (app && app->version) ? app->version : "unknown");
            if (!meta_only)
            {
                cJSON *parsed = cJSON_Parse(cfg_data);
                if (parsed)
                    cJSON_AddItemToObject(res, "config", parsed);
                else
                    cJSON_AddStringToObject(res, "raw", cfg_data);
            }
            free(cfg_data);
            ble_send_ctrl_json(res);
        }
    }
    else if (strcmp(cmd, "rm") == 0)
    {
        const char *path = cJSON_GetStringValue(cJSON_GetObjectItem(req, "path"));
        if (!is_safe_sd_path(path) || strcmp(path, RG_STORAGE_ROOT) == 0)
        {
            ble_send_error(cmd, "bad_path");
            cJSON_Delete(req);
            return;
        }
        xSemaphoreTake(s_io_mutex, portMAX_DELAY);
        bool ok = rg_storage_delete(path);
        xSemaphoreGive(s_io_mutex);
        if (ok)
            s_dirty = true;
        refresh_free_space();

        cJSON *res = cJSON_CreateObject();
        cJSON_AddBoolToObject(res, "ok", ok);
        cJSON_AddStringToObject(res, "cmd", "rm");
        cJSON_AddStringToObject(res, "path", path);
        ble_send_ctrl_json(res);
    }
    else if (strcmp(cmd, "mv") == 0)
    {
        const char *from = cJSON_GetStringValue(cJSON_GetObjectItem(req, "from"));
        const char *to = cJSON_GetStringValue(cJSON_GetObjectItem(req, "to"));
        if (!is_safe_sd_path(from) || !is_safe_sd_path(to) ||
            strcmp(from, RG_STORAGE_ROOT) == 0 || strcmp(to, RG_STORAGE_ROOT) == 0)
        {
            ble_send_error(cmd, "bad_path");
            cJSON_Delete(req);
            return;
        }
        xSemaphoreTake(s_io_mutex, portMAX_DELAY);
        bool ok = (rename(from, to) == 0);
        xSemaphoreGive(s_io_mutex);
        if (!ok)
        {
            ble_send_error(cmd, "rename_failed");
        }
        else
        {
            s_dirty = true;
            cJSON *res = cJSON_CreateObject();
            cJSON_AddBoolToObject(res, "ok", true);
            cJSON_AddStringToObject(res, "cmd", "mv");
            cJSON_AddStringToObject(res, "to", to);
            ble_send_ctrl_json(res);
        }
    }
    else if (strcmp(cmd, "mkdir") == 0)
    {
        const char *path = cJSON_GetStringValue(cJSON_GetObjectItem(req, "path"));
        if (!is_safe_sd_path(path))
        {
            ble_send_error(cmd, "bad_path");
            cJSON_Delete(req);
            return;
        }
        xSemaphoreTake(s_io_mutex, portMAX_DELAY);
        bool ok = rg_storage_mkdir(path);
        xSemaphoreGive(s_io_mutex);
        if (ok)
            s_dirty = true;

        cJSON *res = cJSON_CreateObject();
        cJSON_AddBoolToObject(res, "ok", ok);
        cJSON_AddStringToObject(res, "cmd", "mkdir");
        cJSON_AddStringToObject(res, "path", path);
        ble_send_ctrl_json(res);
    }
    else if (strcmp(cmd, "favorites") == 0)
    {
        cJSON *res = cJSON_CreateObject();
        cJSON_AddBoolToObject(res, "ok", true);
        cJSON_AddStringToObject(res, "cmd", "favorites");
        cJSON *items = cJSON_AddArrayToObject(res, "items");

        xSemaphoreTake(s_ui_mutex, portMAX_DELAY);
        const book_t *fav = bookmark_get(BOOK_TYPE_FAVORITE);
        if (fav && fav->items)
        {
            for (size_t i = 0; i < fav->capacity; ++i)
            {
                const retro_file_t *rf = &fav->items[i];
                if (rf->type != RETRO_TYPE_FILE || !rf->name || !rf->folder)
                    continue;
                char full[RG_PATH_MAX + 1];
                snprintf(full, sizeof(full), "%s/%s", rf->folder, rf->name);
                cJSON *obj = cJSON_CreateObject();
                cJSON_AddStringToObject(obj, "sys", (rf->app && rf->app->short_name[0]) ? rf->app->short_name : "");
                cJSON_AddStringToObject(obj, "name", rf->name);
                cJSON_AddStringToObject(obj, "path", full);
                cJSON_AddItemToArray(items, obj);
            }
        }
        xSemaphoreGive(s_ui_mutex);
        ble_send_ctrl_json(res);
    }
    else if (strcmp(cmd, "favorite_set") == 0)
    {
        const char *path = cJSON_GetStringValue(cJSON_GetObjectItem(req, "path"));
        cJSON *jfav = cJSON_GetObjectItem(req, "fav");
        if (!is_safe_sd_path(path) || !cJSON_IsBool(jfav))
        {
            ble_send_error(cmd, "bad_args");
            cJSON_Delete(req);
            return;
        }
        bool fav_val = cJSON_IsTrue(jfav);
        retro_file_t tmp = {0};
        if (!application_path_to_file(path, &tmp))
        {
            ble_send_error(cmd, "not_found");
            cJSON_Delete(req);
            return;
        }
        free((void *)tmp.name);

        xSemaphoreTake(s_ui_mutex, portMAX_DELAY);
        snprintf(s_ui_fav_path, sizeof(s_ui_fav_path), "%s", path);
        s_ui_fav_val = fav_val;
        xSemaphoreGive(s_ui_mutex);

        bool ok = dispatch_ui_request_wait(BLE_UI_REQ_FAV_SET, 450);
        if (ok)
        {
            s_dirty = true;
            cJSON *res = cJSON_CreateObject();
            cJSON_AddBoolToObject(res, "ok", true);
            cJSON_AddStringToObject(res, "cmd", "favorite_set");
            cJSON_AddBoolToObject(res, "fav", fav_val);
            ble_send_ctrl_json(res);
        }
        else
        {
            ble_send_error(cmd, "busy");
        }
    }
    else if (strcmp(cmd, "launch") == 0)
    {
        const char *path = cJSON_GetStringValue(cJSON_GetObjectItem(req, "path"));
        if (!is_safe_sd_path(path) || !rg_storage_exists(path))
        {
            ble_send_error(cmd, "not_found");
            cJSON_Delete(req);
            return;
        }
        retro_file_t tmp = {0};
        if (!application_path_to_file(path, &tmp))
        {
            ble_send_error(cmd, "not_found");
            cJSON_Delete(req);
            return;
        }
        free((void *)tmp.name);

        bool resume = cJSON_IsTrue(cJSON_GetObjectItem(req, "resume"));
        cJSON *jslot = cJSON_GetObjectItem(req, "slot");
        int slot = cJSON_IsNumber(jslot) ? jslot->valueint : -1;

        cJSON *res = cJSON_CreateObject();
        cJSON_AddBoolToObject(res, "ok", true);
        cJSON_AddStringToObject(res, "cmd", "launch");
        cJSON_AddStringToObject(res, "path", path);
        ble_send_ctrl_json(res);

        xSemaphoreTake(s_ui_mutex, portMAX_DELAY);
        snprintf(s_pending_launch.path, sizeof(s_pending_launch.path), "%s", path);
        s_pending_launch.resume = resume;
        s_pending_launch.slot = slot;
        s_pending_launch.valid = true;
        s_pending_launch_at = rg_system_timer() + BLE_ACTION_DELAY_US;
        xSemaphoreGive(s_ui_mutex);
    }
    else if (strcmp(cmd, "put_begin") == 0)
    {
        const char *path = cJSON_GetStringValue(cJSON_GetObjectItem(req, "path"));
        cJSON *jsize = cJSON_GetObjectItem(req, "size");
        if (!is_safe_sd_path(path) || strcmp(path, RG_STORAGE_ROOT) == 0 || !cJSON_IsNumber(jsize) || jsize->valuedouble < 0)
        {
            ble_send_error(cmd, "bad_args");
            cJSON_Delete(req);
            return;
        }

        xSemaphoreTake(s_io_mutex, portMAX_DELAY);
        put_close_locked(true);
        get_close_locked();

        if (!s_put_buf)
            s_put_buf = rg_alloc(BLE_PUT_BUF_LEN, MEM_SLOW);

        // Create parent directories if missing
        char *parent = strdup(path);
        if (parent)
        {
            char *slash = strrchr(parent, '/');
            if (slash && slash > parent + strlen(RG_STORAGE_ROOT))
            {
                *slash = 0;
                rg_storage_mkdir(parent);
            }
            free(parent);
        }

        s_put_fp = s_put_buf ? fopen(path, "wb") : NULL;
        bool ok = (s_put_fp != NULL);
        if (ok)
        {
            snprintf(s_put_path, sizeof(s_put_path), "%s", path);
            s_put_expected_size = (uint32_t)jsize->valuedouble;
            s_put_received = 0;
            s_put_crc = 0;
            s_put_expected_seq = 0;
            s_put_pkt_since_ack = 0;
            s_put_buf_len = 0;
        }
        xSemaphoreGive(s_io_mutex);

        if (!ok)
        {
            ble_send_error(cmd, "open_failed");
        }
        else
        {
            cJSON *res = cJSON_CreateObject();
            cJSON_AddBoolToObject(res, "ok", true);
            cJSON_AddStringToObject(res, "cmd", "put_begin");
            cJSON_AddNumberToObject(res, "chunk", effective_chunk_size());
            ble_send_ctrl_json(res);
        }
    }
    else if (strcmp(cmd, "put_end") == 0)
    {
        cJSON *jcrc = cJSON_GetObjectItem(req, "crc");
        bool has_crc = cJSON_IsNumber(jcrc);
        uint32_t want_crc = has_crc ? (uint32_t)jcrc->valuedouble : 0;

        xSemaphoreTake(s_io_mutex, portMAX_DELAY);
        bool ok = false;
        const char *err = NULL;
        uint32_t rx = s_put_received;
        uint32_t crc = s_put_crc;
        if (!s_put_fp)
        {
            err = "no_active_put";
        }
        else if (!put_flush_locked())
        {
            err = "write_failed";
            put_close_locked(true);
        }
        else if (rx != s_put_expected_size)
        {
            err = "size_mismatch";
            put_close_locked(true);
        }
        else if (has_crc && crc != want_crc)
        {
            err = "crc_mismatch";
            put_close_locked(true);
        }
        else
        {
            put_close_locked(false);
            ok = true;
            s_dirty = true;
        }
        xSemaphoreGive(s_io_mutex);

        if (ok)
        {
            refresh_free_space();
            cJSON *res = cJSON_CreateObject();
            cJSON_AddBoolToObject(res, "ok", true);
            cJSON_AddStringToObject(res, "cmd", "put_end");
            cJSON_AddNumberToObject(res, "bytes", (double)rx);
            cJSON_AddNumberToObject(res, "crc", (double)crc);
            ble_send_ctrl_json(res);
        }
        else
        {
            ble_send_error(cmd, err);
        }
    }
    else if (strcmp(cmd, "put_abort") == 0)
    {
        xSemaphoreTake(s_io_mutex, portMAX_DELAY);
        put_close_locked(true);
        xSemaphoreGive(s_io_mutex);
        cJSON *res = cJSON_CreateObject();
        cJSON_AddBoolToObject(res, "ok", true);
        cJSON_AddStringToObject(res, "cmd", "put_abort");
        ble_send_ctrl_json(res);
    }
    else if (strcmp(cmd, "get_begin") == 0)
    {
        const char *path = cJSON_GetStringValue(cJSON_GetObjectItem(req, "path"));
        if (!is_safe_sd_path(path))
        {
            ble_send_error(cmd, "bad_path");
            cJSON_Delete(req);
            return;
        }
        xSemaphoreTake(s_io_mutex, portMAX_DELAY);
        get_close_locked();
        put_close_locked(true);
        s_get_fp = fopen(path, "rb");
        bool ok = false;
        uint32_t fsz = 0;
        if (s_get_fp)
        {
            fseek(s_get_fp, 0, SEEK_END);
            long pos = ftell(s_get_fp);
            fseek(s_get_fp, 0, SEEK_SET);
            if (pos >= 0)
            {
                s_get_size = fsz = (uint32_t)pos;
                s_get_seq = 0;
                ok = true;
            }
            else
            {
                get_close_locked();
            }
        }
        xSemaphoreGive(s_io_mutex);

        if (!ok)
        {
            ble_send_error(cmd, "open_failed");
        }
        else
        {
            cJSON *res = cJSON_CreateObject();
            cJSON_AddBoolToObject(res, "ok", true);
            cJSON_AddStringToObject(res, "cmd", "get_begin");
            cJSON_AddNumberToObject(res, "size", (double)fsz);
            cJSON_AddNumberToObject(res, "chunk", effective_chunk_size());
            ble_send_ctrl_json(res);
        }
    }
    else if (strcmp(cmd, "get_chunk") == 0)
    {
        cJSON *joff = cJSON_GetObjectItem(req, "offset");
        cJSON *jlen = cJSON_GetObjectItem(req, "len");
        uint32_t offset = cJSON_IsNumber(joff) ? (uint32_t)RG_MAX(0.0, joff->valuedouble) : 0;
        uint16_t max_chunk = effective_chunk_size();
        uint16_t req_len = cJSON_IsNumber(jlen) ? (uint16_t)RG_MIN((double)max_chunk, RG_MAX(1.0, jlen->valuedouble)) : max_chunk;

        uint8_t pkt[502];
        size_t got = 0;
        bool eof = false;
        bool ok = false;
        uint16_t seq = 0;

        xSemaphoreTake(s_io_mutex, portMAX_DELAY);
        if (s_get_fp)
        {
            s_stream_active = false;
            if (fseek(s_get_fp, (long)offset, SEEK_SET) == 0)
            {
                got = fread(pkt + 2, 1, req_len, s_get_fp);
                seq = s_get_seq++;
                pkt[0] = (uint8_t)(seq & 0xFF);
                pkt[1] = (uint8_t)((seq >> 8) & 0xFF);
                eof = (offset + got >= s_get_size) || (got == 0);
                ok = true;
            }
        }
        xSemaphoreGive(s_io_mutex);

        if (!ok)
        {
            ble_send_error(cmd, "no_active_get");
        }
        else
        {
            if (got > 0 && s_sub_data)
                ble_notify_bytes(s_data_handle, pkt, got + 2);
            if (eof)
            {
                cJSON *res = cJSON_CreateObject();
                cJSON_AddBoolToObject(res, "ok", true);
                cJSON_AddStringToObject(res, "cmd", "get_chunk");
                cJSON_AddNumberToObject(res, "offset", (double)offset);
                cJSON_AddNumberToObject(res, "len", (double)got);
                cJSON_AddBoolToObject(res, "eof", true);
                ble_send_ctrl_json(res);
            }
        }
    }
    else if (strcmp(cmd, "get_stream") == 0)
    {
        cJSON *joff = cJSON_GetObjectItem(req, "offset");
        cJSON *jlen = cJSON_GetObjectItem(req, "len");
        cJSON *jchunk = cJSON_GetObjectItem(req, "chunk");
        uint32_t offset = cJSON_IsNumber(joff) ? (uint32_t)RG_MAX(0.0, joff->valuedouble) : 0;
        uint16_t max_chunk = effective_chunk_size();
        uint16_t chunk = cJSON_IsNumber(jchunk)
            ? (uint16_t)clamp_int(jchunk->valueint, 16, max_chunk)
            : max_chunk;

        xSemaphoreTake(s_io_mutex, portMAX_DELAY);
        bool ok = (s_get_fp != NULL && offset <= s_get_size);
        if (ok)
        {
            uint32_t max_rem = s_get_size - offset;
            uint32_t len = cJSON_IsNumber(jlen) ? (uint32_t)RG_MAX(0.0, jlen->valuedouble) : max_rem;
            if (len > max_rem)
                len = max_rem;
            s_stream_offset = offset;
            s_stream_remaining = len;
            s_stream_chunk = chunk;
            s_stream_seq = 0;
            s_stream_window_left = BLE_STREAM_WINDOW;
            s_stream_ack_deadline = rg_system_timer() + 15000000LL;
            s_stream_active = (len > 0);
        }
        xSemaphoreGive(s_io_mutex);

        if (!ok)
        {
            ble_send_error(cmd, "no_active_get");
        }
        else
        {
            cJSON *res = cJSON_CreateObject();
            cJSON_AddBoolToObject(res, "ok", true);
            cJSON_AddStringToObject(res, "cmd", "get_stream");
            ble_send_ctrl_json(res);
        }
    }
    else if (strcmp(cmd, "get_end") == 0)
    {
        xSemaphoreTake(s_io_mutex, portMAX_DELAY);
        get_close_locked();
        xSemaphoreGive(s_io_mutex);
        cJSON *res = cJSON_CreateObject();
        cJSON_AddBoolToObject(res, "ok", true);
        cJSON_AddStringToObject(res, "cmd", "get_end");
        ble_send_ctrl_json(res);
    }
    else
    {
        ble_send_error(cmd, "unknown_cmd");
    }

    cJSON_Delete(req);
}

static void handle_ctrl_bytes(const uint8_t *data, size_t len)
{
    for (size_t i = 0; i < len; ++i)
    {
        char ch = (char)data[i];
        if (ch == '\r')
            continue;
        if (ch == '\n')
        {
            if (s_ctrl_rx_len > 0)
            {
                s_ctrl_rx[s_ctrl_rx_len] = 0;
                handle_ctrl_command(s_ctrl_rx);
                s_ctrl_rx_len = 0;
            }
        }
        else if (s_ctrl_rx_len + 1 < BLE_CTRL_BUF_LEN)
        {
            s_ctrl_rx[s_ctrl_rx_len++] = ch;
        }
        else
        {
            s_ctrl_rx_len = 0;
            ble_send_error(NULL, "cmd_too_long");
        }
    }

    // Also allow single-write JSON payloads without trailing newline
    if (s_ctrl_rx_len >= 2 && s_ctrl_rx[0] == '{' && s_ctrl_rx[s_ctrl_rx_len - 1] == '}')
    {
        int depth = 0;
        bool in_str = false;
        bool esc = false;
        for (size_t i = 0; i < s_ctrl_rx_len; ++i)
        {
            char c = s_ctrl_rx[i];
            if (esc) { esc = false; continue; }
            if (c == '\\' && in_str) { esc = true; continue; }
            if (c == '"') { in_str = !in_str; continue; }
            if (!in_str)
            {
                if (c == '{') depth++;
                else if (c == '}') depth--;
            }
        }
        if (depth == 0)
        {
            s_ctrl_rx[s_ctrl_rx_len] = 0;
            handle_ctrl_command(s_ctrl_rx);
            s_ctrl_rx_len = 0;
        }
    }
}

static void handle_data_bytes(const uint8_t *data, size_t len)
{
    if (len < 2)
        return;

    uint16_t seq = (uint16_t)data[0] | ((uint16_t)data[1] << 8);
    const uint8_t *payload = data + 2;
    size_t plen = len - 2;

    if (s_sd_locked)
    {
        ble_send_error("data", "sd_locked_usb");
        return;
    }

    xSemaphoreTake(s_io_mutex, portMAX_DELAY);
    if (!s_put_fp || !s_put_buf)
    {
        xSemaphoreGive(s_io_mutex);
        return;
    }

    if (seq != s_put_expected_seq)
    {
        uint16_t expected = s_put_expected_seq;
        xSemaphoreGive(s_io_mutex);
        char errbuf[96];
        snprintf(errbuf, sizeof(errbuf), "{\"evt\":\"rx_err\",\"expected\":%u,\"got\":%u}",
                 (unsigned)expected, (unsigned)seq);
        ble_send_ctrl_text(errbuf);
        return;
    }

    bool write_ok = true;
    size_t off = 0;
    while (off < plen && write_ok)
    {
        size_t space = BLE_PUT_BUF_LEN - s_put_buf_len;
        size_t take = plen - off;
        if (take > space)
            take = space;
        memcpy(s_put_buf + s_put_buf_len, payload + off, take);
        s_put_buf_len += take;
        off += take;
        if (s_put_buf_len == BLE_PUT_BUF_LEN)
            write_ok = put_flush_locked();
    }

    if (!write_ok)
    {
        put_close_locked(true);
        xSemaphoreGive(s_io_mutex);
        ble_send_error("data", "write_failed");
        return;
    }

    s_put_crc = rg_crc32(s_put_crc, payload, plen);
    s_put_received += (uint32_t)plen;
    s_put_expected_seq++;
    s_put_pkt_since_ack++;

    bool send_ack = (s_put_pkt_since_ack >= BLE_ACK_INTERVAL) ||
                    (s_put_expected_size > 0 && s_put_received >= s_put_expected_size);
    uint16_t next_seq = s_put_expected_seq;
    uint32_t rx_bytes = s_put_received;
    if (send_ack)
        s_put_pkt_since_ack = 0;
    xSemaphoreGive(s_io_mutex);

    if (send_ack)
    {
        char ackbuf[96];
        snprintf(ackbuf, sizeof(ackbuf), "{\"evt\":\"rx\",\"seq\":%u,\"bytes\":%u}",
                 (unsigned)next_seq, (unsigned)rx_bytes);
        ble_send_ctrl_text(ackbuf);
    }
}

static void stream_step(void)
{
    if (!s_stream_active || !s_connected || s_sd_locked || !s_sub_data)
    {
        if (s_stream_active && (!s_connected || s_sd_locked))
            s_stream_active = false;
        return;
    }

    if (s_stream_window_left <= 0)
    {
        if (rg_system_timer() >= s_stream_ack_deadline)
            s_stream_active = false;
        return;
    }

    uint8_t pkt[502];
    size_t got = 0;
    uint16_t seq = 0;

    xSemaphoreTake(s_io_mutex, portMAX_DELAY);
    if (s_get_fp && s_stream_remaining > 0)
    {
        uint32_t want = (s_stream_remaining < s_stream_chunk) ? s_stream_remaining : s_stream_chunk;
        if (fseek(s_get_fp, (long)s_stream_offset, SEEK_SET) == 0)
            got = fread(pkt + 2, 1, want, s_get_fp);
        if (got > 0)
        {
            seq = s_stream_seq++;
            pkt[0] = (uint8_t)(seq & 0xFF);
            pkt[1] = (uint8_t)((seq >> 8) & 0xFF);
            s_stream_offset += (uint32_t)got;
            s_stream_remaining -= (uint32_t)got;
            s_stream_window_left--;
            if (s_stream_remaining == 0)
                s_stream_active = false;
        }
        else
        {
            s_stream_active = false;
        }
    }
    else
    {
        s_stream_active = false;
    }
    xSemaphoreGive(s_io_mutex);

    if (got > 0)
    {
        if (!ble_notify_bytes(s_data_handle, pkt, got + 2))
            s_stream_active = false;
    }
}

static void ble_worker_task(void *arg)
{
    (void)arg;
    int64_t next_status_push = rg_system_timer() + 10000000LL;
    refresh_free_space();

    while (true)
    {
        TickType_t wait_ticks = (s_stream_active && s_stream_window_left > 0) ? 0 : pdMS_TO_TICKS(100);
        ble_msg_t msg = {0};
        if (xQueueReceive(s_queue, &msg, wait_ticks) == pdTRUE)
        {
            switch (msg.type)
            {
                case BLE_MSG_CTRL:
                    if (msg.buf && msg.len > 0)
                        handle_ctrl_bytes(msg.buf, msg.len);
                    break;
                case BLE_MSG_DATA:
                    if (msg.buf && msg.len > 0)
                        handle_data_bytes(msg.buf, msg.len);
                    break;
                case BLE_MSG_DISCONNECT:
                    xSemaphoreTake(s_io_mutex, portMAX_DELAY);
                    put_close_locked(true);
                    get_close_locked();
                    s_ctrl_rx_len = 0;
                    xSemaphoreGive(s_io_mutex);
                    break;
                case BLE_MSG_REFRESH_FREE:
                    refresh_free_space();
                    break;
                default:
                    break;
            }
            free(msg.buf);
        }

        if (s_stream_active)
            stream_step();

        int64_t now = rg_system_timer();
        if (now >= next_status_push)
        {
            next_status_push = now + 10000000LL;
            if (!s_sd_locked && !s_put_fp && !s_get_fp)
                refresh_free_space();
            if (s_connected && s_sub_status && !s_stream_active)
            {
                char sbuf[512];
                format_status_json(sbuf, sizeof(sbuf));
                ble_notify_bytes(s_status_handle, (const uint8_t *)sbuf, strlen(sbuf));
            }
        }
    }
}

static void enqueue_msg(ble_msg_type_t type, struct os_mbuf *om)
{
    if (!s_queue)
        return;

    ble_msg_t msg = {.type = type, .len = 0, .buf = NULL};
    if (om)
    {
        uint16_t plen = OS_MBUF_PKTLEN(om);
        if (plen == 0 || plen > BLE_MAX_PKT_LEN)
            return;
        msg.buf = malloc(plen);
        if (!msg.buf)
            return;
        if (ble_hs_mbuf_to_flat(om, msg.buf, plen, &msg.len) != 0)
        {
            free(msg.buf);
            return;
        }
    }
    if (xQueueSend(s_queue, &msg, pdMS_TO_TICKS(50)) != pdTRUE)
    {
        free(msg.buf);
        RG_LOGW("BLE queue full, dropped msg type=%d", (int)type);
    }
}

static int gatt_svc_access(uint16_t conn_handle, uint16_t attr_handle,
                           struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle;
    (void)arg;

    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR && attr_handle == s_status_handle)
    {
        char sbuf[512];
        format_status_json(sbuf, sizeof(sbuf));
        int rc = os_mbuf_append(ctxt->om, sbuf, (uint16_t)strlen(sbuf));
        return (rc == 0) ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
    }

    if (ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR)
    {
        if (attr_handle == s_ctrl_handle)
        {
            enqueue_msg(BLE_MSG_CTRL, ctxt->om);
            return 0;
        }
        if (attr_handle == s_data_handle)
        {
            enqueue_msg(BLE_MSG_DATA, ctxt->om);
            return 0;
        }
    }

    return BLE_ATT_ERR_UNLIKELY;
}

static const struct ble_gatt_svc_def s_gatt_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &s_svc_uuid.u,
        .characteristics = (struct ble_gatt_chr_def[])
        {
            {
                .uuid = &s_chr_status_uuid.u,
                .access_cb = gatt_svc_access,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY,
                .val_handle = &s_status_handle,
            },
            {
                .uuid = &s_chr_ctrl_uuid.u,
                .access_cb = gatt_svc_access,
                .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP | BLE_GATT_CHR_F_NOTIFY,
                .val_handle = &s_ctrl_handle,
            },
            {
                .uuid = &s_chr_data_uuid.u,
                .access_cb = gatt_svc_access,
                .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP | BLE_GATT_CHR_F_NOTIFY,
                .val_handle = &s_data_handle,
            },
            {0},
        },
    },
    {0},
};

static void ble_stop_advertising(void)
{
    if (ble_gap_adv_active())
        ble_gap_adv_stop();
}

static void ble_start_advertising(void)
{
    if (!s_enabled || !s_stack_synced || s_connected)
        return;
    if (ble_gap_adv_active())
        return;

    struct ble_hs_adv_fields fields = {0};
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.uuids128 = &s_svc_uuid;
    fields.num_uuids128 = 1;
    fields.uuids128_is_complete = 1;
    int rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0)
    {
        RG_LOGE("BLE adv set_fields failed: %d", rc);
        return;
    }

    struct ble_hs_adv_fields rsp_fields = {0};
    const char *name = ble_svc_gap_device_name();
    rsp_fields.name = (uint8_t *)name;
    rsp_fields.name_len = (uint8_t)strlen(name);
    rsp_fields.name_is_complete = 1;
    rsp_fields.tx_pwr_lvl_is_present = 1;
    rsp_fields.tx_pwr_lvl = BLE_HS_ADV_TX_PWR_LVL_AUTO;
    rc = ble_gap_adv_rsp_set_fields(&rsp_fields);
    if (rc != 0)
    {
        RG_LOGE("BLE adv rsp_set_fields failed: %d", rc);
        return;
    }

    struct ble_gap_adv_params adv_params = {0};
    adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
    adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    adv_params.itvl_min = 0x00A0; // 100 ms
    adv_params.itvl_max = 0x00F0; // 150 ms

    rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER,
                           &adv_params, ble_gap_event, NULL);
    if (rc != 0)
        RG_LOGE("BLE adv start failed: %d", rc);
    else
        RG_LOGI("BLE Companion v2.1 advertising as '%s' (%s)", name, s_mac_str);

    ble_update_sys_state();
}

static int ble_gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type)
    {
        case BLE_GAP_EVENT_CONNECT:
            if (event->connect.status == 0)
            {
                s_connected = true;
                s_conn_handle = event->connect.conn_handle;
                s_conn_mtu = 23;
                s_sub_status = false;
                s_sub_ctrl = false;
                s_sub_data = false;
                RG_LOGI("BLE client connected (handle=%d)", (int)s_conn_handle);
                ble_update_sys_state();
            }
            else
            {
                s_connected = false;
                s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
                ble_start_advertising();
            }
            return 0;

        case BLE_GAP_EVENT_DISCONNECT:
            RG_LOGI("BLE client disconnected (reason=%d)", event->disconnect.reason);
            s_connected = false;
            s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
            s_conn_mtu = 23;
            s_sub_status = false;
            s_sub_ctrl = false;
            s_sub_data = false;
            s_stream_active = false;
            enqueue_msg(BLE_MSG_DISCONNECT, NULL);
            ble_update_sys_state();
            if (s_enabled)
                ble_start_advertising();
            return 0;

        case BLE_GAP_EVENT_MTU:
            s_conn_mtu = event->mtu.value;
            RG_LOGI("BLE MTU negotiated: %u", (unsigned)s_conn_mtu);
            return 0;

        case BLE_GAP_EVENT_SUBSCRIBE:
            if (event->subscribe.attr_handle == s_status_handle)
                s_sub_status = event->subscribe.cur_notify;
            else if (event->subscribe.attr_handle == s_ctrl_handle)
                s_sub_ctrl = event->subscribe.cur_notify;
            else if (event->subscribe.attr_handle == s_data_handle)
                s_sub_data = event->subscribe.cur_notify;
            return 0;

        case BLE_GAP_EVENT_ADV_COMPLETE:
            if (s_enabled && !s_connected)
                ble_start_advertising();
            return 0;

        default:
            return 0;
    }
}

static void ble_on_reset(int reason)
{
    RG_LOGW("BLE host reset: reason=%d", reason);
    s_stack_synced = false;
    s_connected = false;
    s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    s_stream_active = false;
    ble_update_sys_state();
}

static void ble_on_sync(void)
{
    int rc = ble_hs_util_ensure_addr(0);
    if (rc != 0)
    {
        RG_LOGE("BLE ensure_addr failed: %d", rc);
        return;
    }
    rc = ble_hs_id_infer_auto(0, &s_own_addr_type);
    if (rc != 0)
    {
        RG_LOGE("BLE id_infer_auto failed: %d", rc);
        return;
    }
    rc = ble_hs_id_copy_addr(s_own_addr_type, s_mac_addr, NULL);
    if (rc == 0)
    {
        snprintf(s_mac_str, sizeof(s_mac_str), "%02X:%02X:%02X:%02X:%02X:%02X",
                 s_mac_addr[5], s_mac_addr[4], s_mac_addr[3],
                 s_mac_addr[2], s_mac_addr[1], s_mac_addr[0]);
    }

    s_stack_synced = true;
    RG_LOGI("BLE Companion v2.1 ready (name='%s', addr=%s)", BLE_COMPANION_DEVICE_NAME, s_mac_str);

    if (s_enabled)
        ble_start_advertising();
    ble_update_sys_state();
}

static void ble_host_task(void *param)
{
    (void)param;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

static bool ble_start_stack(void)
{
    if (s_stack_started)
        return true;

    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND)
    {
        nvs_flash_erase();
        ret = nvs_flash_init();
    }
    if (ret != ESP_OK)
    {
        RG_LOGE("NVS init failed for BLE: 0x%x", ret);
        return false;
    }

    if (!s_io_mutex)
        s_io_mutex = xSemaphoreCreateMutex();
    if (!s_ui_mutex)
        s_ui_mutex = xSemaphoreCreateMutex();
    if (!s_ui_req_done)
        s_ui_req_done = xSemaphoreCreateBinary();
    if (!s_queue)
        s_queue = xQueueCreate(BLE_QUEUE_LEN, sizeof(ble_msg_t));
    if (!s_io_mutex || !s_ui_mutex || !s_ui_req_done || !s_queue)
    {
        RG_LOGE("Failed to allocate BLE sync primitives");
        return false;
    }

    if (!s_worker_task)
    {
        BaseType_t ok = xTaskCreate(ble_worker_task, "ble_worker", 6144, NULL, 3, &s_worker_task);
        if (ok != pdPASS)
        {
            RG_LOGE("Failed to create ble_worker task");
            return false;
        }
    }

    ret = nimble_port_init();
    if (ret != ESP_OK)
    {
        RG_LOGE("nimble_port_init failed: 0x%x", ret);
        return false;
    }

    ble_hs_cfg.reset_cb = ble_on_reset;
    ble_hs_cfg.sync_cb = ble_on_sync;
    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_NO_IO;
    ble_hs_cfg.sm_bonding = 0;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_sc = 0;

    ble_svc_gap_init();
    ble_svc_gatt_init();

    int rc = ble_gatts_count_cfg(s_gatt_svcs);
    if (rc != 0)
    {
        RG_LOGE("ble_gatts_count_cfg failed: %d", rc);
        return false;
    }
    rc = ble_gatts_add_svcs(s_gatt_svcs);
    if (rc != 0)
    {
        RG_LOGE("ble_gatts_add_svcs failed: %d", rc);
        return false;
    }

    ble_svc_gap_device_name_set(BLE_COMPANION_DEVICE_NAME);
    ble_att_set_preferred_mtu(512);

    s_stack_started = true;
    nimble_port_freertos_init(ble_host_task);
    return true;
}

void ble_companion_init(void)
{
    bool enabled = rg_settings_get_number(NS_APP, SETTING_BT_ENABLED, 1) != 0;
    s_enabled = enabled;
    if (enabled)
    {
        if (!ble_start_stack())
        {
            s_enabled = false;
            RG_LOGE("BLE Companion disabled due to init failure");
        }
    }
    ble_update_sys_state();
}

void ble_companion_set_enabled(bool enabled)
{
    rg_settings_set_number(NS_APP, SETTING_BT_ENABLED, enabled ? 1 : 0);
    rg_settings_commit();

    if (enabled == s_enabled)
        return;

    s_enabled = enabled;
    if (enabled)
    {
        if (!s_stack_started)
            ble_start_stack();
        else if (s_stack_synced)
            ble_start_advertising();
    }
    else
    {
        ble_stop_advertising();
        if (s_connected && s_conn_handle != BLE_HS_CONN_HANDLE_NONE)
            ble_gap_terminate(s_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    }
    ble_update_sys_state();
}

bool ble_companion_is_enabled(void)
{
    return s_enabled;
}

bool ble_companion_is_connected(void)
{
    return s_connected;
}

bool ble_companion_is_busy(void)
{
    return (s_put_fp != NULL) || (s_get_fp != NULL) || s_stream_active;
}

void ble_companion_get_mac_str(char *buf, size_t size)
{
    if (!buf || size == 0)
        return;
    snprintf(buf, size, "%s", s_stack_synced ? s_mac_str : "--:--:--:--:--:--");
}

void ble_companion_set_sd_locked(bool locked)
{
    s_sd_locked = locked;
    if (locked && s_io_mutex)
    {
        xSemaphoreTake(s_io_mutex, portMAX_DELAY);
        put_close_locked(true);
        get_close_locked();
        xSemaphoreGive(s_io_mutex);
    }
    else if (!locked && s_queue)
    {
        ble_msg_t msg = {.type = BLE_MSG_REFRESH_FREE, .len = 0, .buf = NULL};
        xQueueSend(s_queue, &msg, 0);
    }
}

bool ble_companion_consume_dirty(void)
{
    if (!s_dirty)
        return false;
    s_dirty = false;
    return true;
}

uint32_t ble_companion_consume_keys(void)
{
    if (!s_ui_mutex)
        return 0;
    uint32_t key = 0;
    xSemaphoreTake(s_ui_mutex, portMAX_DELAY);
    if (s_key_tail != s_key_head)
    {
        key = s_key_ring[s_key_tail];
        s_key_tail = (uint8_t)((s_key_tail + 1) % BLE_KEY_RING_LEN);
    }
    xSemaphoreGive(s_ui_mutex);
    return key;
}

ble_power_action_t ble_companion_consume_power(void)
{
    if (!s_ui_mutex)
        return BLE_POWER_NONE;
    ble_power_action_t act = BLE_POWER_NONE;
    xSemaphoreTake(s_ui_mutex, portMAX_DELAY);
    if (s_pending_power != BLE_POWER_NONE && rg_system_timer() >= s_pending_power_at)
    {
        act = s_pending_power;
        s_pending_power = BLE_POWER_NONE;
    }
    xSemaphoreGive(s_ui_mutex);
    return act;
}

bool ble_companion_consume_launch(ble_launch_req_t *out)
{
    if (!s_ui_mutex || !out)
        return false;
    bool got = false;
    xSemaphoreTake(s_ui_mutex, portMAX_DELAY);
    if (s_pending_launch.valid && rg_system_timer() >= s_pending_launch_at)
    {
        *out = s_pending_launch;
        s_pending_launch.valid = false;
        got = true;
    }
    xSemaphoreGive(s_ui_mutex);
    return got;
}

bool ble_companion_has_pending_action(void)
{
    if (!s_ui_mutex)
        return false;
    xSemaphoreTake(s_ui_mutex, portMAX_DELAY);
    bool pending = s_pending_launch.valid || (s_pending_power != BLE_POWER_NONE);
    xSemaphoreGive(s_ui_mutex);
    return pending;
}

bool ble_companion_consume_redraw(void)
{
    if (!s_redraw_dirty)
        return false;
    s_redraw_dirty = false;
    return true;
}

void ble_companion_process_ui_requests(void)
{
    if (!s_ui_mutex)
        return;

    ble_ui_req_type_t type = BLE_UI_REQ_NONE;
    ble_settings_patch_t patch = {0};
    char fav_path[RG_PATH_MAX + 1] = {0};
    bool fav_val = false;

    xSemaphoreTake(s_ui_mutex, portMAX_DELAY);
    type = s_ui_req_type;
    if (type == BLE_UI_REQ_SET_SETTINGS)
        patch = s_ui_settings_patch;
    else if (type == BLE_UI_REQ_FAV_SET)
    {
        memcpy(fav_path, s_ui_fav_path, sizeof(fav_path));
        fav_val = s_ui_fav_val;
    }
    s_ui_req_type = BLE_UI_REQ_NONE;
    xSemaphoreGive(s_ui_mutex);

    if (type == BLE_UI_REQ_NONE)
        return;

    bool ok = false;
    if (type == BLE_UI_REQ_SET_SETTINGS)
    {
        bool ui_changed = false;
        if (patch.has_vol)
            rg_audio_set_volume(patch.vol);
        if (patch.has_mute)
            rg_audio_set_mute(patch.mute);
        if (patch.has_bright)
            rg_display_set_backlight((display_backlight_t)patch.bright);
        if (patch.has_theme)
        {
            gui.color_theme = patch.theme;
            gui.theme = &gui.themes[gui.color_theme % RG_COUNT(gui.themes)];
            gui_update_theme();
            ui_changed = true;
        }
        if (patch.has_boot_anim)
            boot_anim_set_mode((boot_anim_mode_t)patch.boot_anim);
        if (patch.has_preview)
        {
            gui.show_preview = patch.preview;
            gui_clear_cover_cache();
            ui_changed = true;
        }
        if (patch.has_lang)
        {
            rg_gui_set_language_id(patch.lang);
            ui_changed = true;
        }
        if (patch.has_scroll)
        {
            gui.scroll_mode = patch.scroll;
            ui_changed = true;
        }
        if (patch.has_start_screen)
        {
            gui.start_screen = patch.start_screen;
            ui_changed = true;
        }
        if (patch.has_startup)
        {
            gui.startup_mode = patch.startup;
            ui_changed = true;
        }
        if (patch.has_hide_empty_home)
        {
            gui.hide_empty_home = patch.hide_empty_home;
            ui_changed = true;
        }
        if (patch.has_hide_empty_lists)
        {
            gui.hide_empty_lists = patch.hide_empty_lists;
            ui_changed = true;
        }
        if (patch.has_show_battery_pct)
        {
            rg_gui_set_show_battery_pct(patch.show_battery_pct);
            ui_changed = true;
        }
        if (patch.has_haptic_mode)
        {
            if (patch.haptic_mode != RG_HAPTIC_OFF && !rg_haptic_is_available())
                rg_haptic_reinit();
            rg_haptic_set_mode((rg_haptic_mode_t)patch.haptic_mode);
        }
        if (patch.has_haptic_style)
        {
            rg_haptic_set_style((rg_haptic_style_t)patch.haptic_style);
        }
        gui_save_config();
        rg_settings_commit();
        if (ui_changed)
            s_redraw_dirty = true;
        ok = true;
    }
    else if (type == BLE_UI_REQ_SYNC_CONFIG)
    {
        gui_save_config();
        rg_settings_commit();
        ok = true;
    }
    else if (type == BLE_UI_REQ_FAV_SET)
    {
        retro_file_t file = {0};
        if (application_path_to_file(fav_path, &file))
        {
            if (fav_val)
                bookmark_add(BOOK_TYPE_FAVORITE, &file);
            else
                bookmark_remove(BOOK_TYPE_FAVORITE, &file);
            s_redraw_dirty = true;
            ok = true;
        }
    }

    s_ui_req_ok = ok;
    if (s_ui_req_done)
        xSemaphoreGive(s_ui_req_done);
}

#else

void ble_companion_init(void)
{
    rg_system_set_bt_state(RG_BT_OFF);
}

void ble_companion_set_enabled(bool enabled)
{
    rg_settings_set_number(NS_APP, SETTING_BT_ENABLED, enabled ? 1 : 0);
    rg_settings_commit();
}

bool ble_companion_is_enabled(void) { return false; }
bool ble_companion_is_connected(void) { return false; }
bool ble_companion_is_busy(void) { return false; }
void ble_companion_get_mac_str(char *buf, size_t size)
{
    if (buf && size > 0)
        snprintf(buf, size, "N/A");
}
void ble_companion_set_sd_locked(bool locked) { (void)locked; }
bool ble_companion_consume_dirty(void) { return false; }
uint32_t ble_companion_consume_keys(void) { return 0; }
ble_power_action_t ble_companion_consume_power(void) { return BLE_POWER_NONE; }
bool ble_companion_consume_launch(ble_launch_req_t *out) { (void)out; return false; }
bool ble_companion_has_pending_action(void) { return false; }
bool ble_companion_consume_redraw(void) { return false; }
void ble_companion_process_ui_requests(void) {}

#endif
