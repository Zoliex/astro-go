#include "rg_system.h"
#include "rg_haptic.h"

#define SETTING_HAPTIC_MODE     "HapticMode"
#define SETTING_HAPTIC_STYLE    "HapticStyle"
#define SETTING_HAPTIC_LIB      "HapticLib"
#define SETTING_HAPTIC_CAL_OK   "HapticCalOk"
#define SETTING_HAPTIC_CAL_COMP "HapticCalComp"
#define SETTING_HAPTIC_CAL_BEMF "HapticCalBemf"
#define SETTING_HAPTIC_CAL_GAIN "HapticCalGain"

#if defined(ESP_PLATFORM) && defined(RG_HAPTIC_DRIVER) && (RG_HAPTIC_DRIVER == 1)

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#ifndef RG_HAPTIC_DRV2605_ADDR
#define RG_HAPTIC_DRV2605_ADDR 0x5A
#endif

// DRV2605L register map
#define DRV2605_REG_STATUS      0x00
#define DRV2605_REG_MODE        0x01
#define DRV2605_REG_RTPIN       0x02
#define DRV2605_REG_LIBRARY     0x03
#define DRV2605_REG_WAVESEQ1    0x04
#define DRV2605_REG_WAVESEQ2    0x05
#define DRV2605_REG_GO          0x0C
#define DRV2605_REG_OVERDRIVE   0x0D
#define DRV2605_REG_SUSTAINPOS  0x0E
#define DRV2605_REG_SUSTAINNEG  0x0F
#define DRV2605_REG_BREAK       0x10
#define DRV2605_REG_RATEDV      0x16
#define DRV2605_REG_CLAMPV      0x17
#define DRV2605_REG_AUTOCALCOMP 0x18
#define DRV2605_REG_AUTOCALBEMF 0x19
#define DRV2605_REG_FEEDBACK    0x1A
#define DRV2605_REG_CONTROL1    0x1B
#define DRV2605_REG_CONTROL2    0x1C
#define DRV2605_REG_CONTROL3    0x1D
#define DRV2605_REG_CONTROL4    0x1E

#define DRV2605_MODE_INTTRIG    0x00
#define DRV2605_MODE_REALTIME   0x05
#define DRV2605_MODE_AUTOCAL    0x07
#define DRV2605_MODE_STANDBY    0x40

// Closed-loop 3V Coin ERM parameters on +5V VDD rail:
// RATEDV = 2.8 V / 21.18 mV = 132 (0x84)
// CLAMPV = 3.8 V / 21.22 mV = 180 (0xB4) — punchy start & reverse brake
#define DRV2605_ERM_RATEDV      0x84
#define DRV2605_ERM_CLAMPV      0xB4
#define DRV2605_ERM_FB_BASE     0x38 // ERM=0, FB_BRAKE_FACTOR=3 (4x), LOOP_GAIN=2 (High)
#define DRV2605_ERM_BEMF_DEF    0x02 // Default BEMF gain = 2 -> FEEDBACK = 0x3A
#define DRV2605_ERM_CONTROL1    0x93 // STARTUP_BOOST=1, DRIVE_TIME=0x13
#define DRV2605_ERM_CONTROL2    0xF5 // BIDIR_INPUT=1, BRAKE_STABILIZER=1
#define DRV2605_ERM_CONTROL3    0x80 // ERM_OPEN_LOOP=0 (closed-loop), SUPPLY_COMP_DIS=0, signed RTP
#define DRV2605_ERM_CONTROL4    0x20 // AUTO_CAL_TIME=2 (~500-700 ms)

#define HAPTIC_DEFAULT_LIB      3    // TS2200 Library C (optimized for Coin ERMs)
#define HAPTIC_CLICK_RATE_US    70000 // 70 ms so Coin ERM finishes active braking

typedef enum
{
    HAPTIC_CMD_EFFECT  = 1,
    HAPTIC_CMD_RUMBLE  = 2,
    HAPTIC_CMD_SET_LIB = 3,
    HAPTIC_CMD_STOP    = 4,
    HAPTIC_CMD_RECONF  = 5,
} haptic_cmd_type_t;

typedef struct
{
    uint8_t type;
    uint8_t value;
    uint8_t enable;
} haptic_cmd_t;

// Waveform table indexed by [style][intensity: LOW, MEDIUM, HIGH]
static const uint8_t click_waveforms[RG_HAPTIC_STYLE_COUNT][3] = {
    [RG_HAPTIC_STYLE_SHARP]  = {6,  5,  4},  // Sharp Click 30 / 60 / 100%
    [RG_HAPTIC_STYLE_STRONG] = {3,  2,  1},  // Strong Click 30 / 60 / 100%
    [RG_HAPTIC_STYLE_CRISP]  = {19, 18, 17}, // Strong Click 3/2/1 (60 / 80 / 100%)
    [RG_HAPTIC_STYLE_SOFT]   = {23, 22, 21}, // Medium Click 3/2/1 (60 / 80 / 100%)
    [RG_HAPTIC_STYLE_BUMP]   = {9,  8,  7},  // Soft Bump 30 / 60 / 100%
    [RG_HAPTIC_STYLE_DOUBLE] = {29, 28, 27}, // Short Double Click Strong (60 / 80 / 100%)
};

static QueueHandle_t haptic_queue = NULL;
static TaskHandle_t haptic_task_handle = NULL;
static uint8_t haptic_addr = RG_HAPTIC_DRV2605_ADDR;
static bool haptic_available = false;
static volatile bool rumble_active = false;
static volatile bool cal_in_progress = false;
static uint8_t last_rumble_enable = 0;
static uint8_t last_rumble_intensity = 0;
static rg_haptic_mode_t haptic_mode = RG_HAPTIC_MEDIUM;
static rg_haptic_style_t haptic_style = RG_HAPTIC_STYLE_SHARP;
static uint8_t haptic_library = HAPTIC_DEFAULT_LIB;
static int64_t last_click_time = 0;

static uint8_t resolve_click_waveform(void)
{
    int col = 1; // Medium
    if (haptic_mode == RG_HAPTIC_LOW)
        col = 0;
    else if (haptic_mode == RG_HAPTIC_HIGH)
        col = 2;

    uint8_t style_idx = (haptic_style < RG_HAPTIC_STYLE_COUNT) ? (uint8_t)haptic_style : RG_HAPTIC_STYLE_SHARP;
    return click_waveforms[style_idx][col];
}

static uint8_t scale_rumble_amplitude(uint8_t intensity_pct)
{
    uint32_t scale = 100;
    if (haptic_mode == RG_HAPTIC_LOW)
        scale = 55;
    else if (haptic_mode == RG_HAPTIC_MEDIUM)
        scale = 80;
    else
        scale = 100;

    uint32_t pct = (intensity_pct > 100 ? 100 : intensity_pct) * scale / 100;
    if (pct == 0)
        return 0;

    // Map 1..100% into useful positive ERM drive range 0x28..0x7F (closed-loop caps at RATEDV)
    return (uint8_t)(0x28 + (pct * (0x7F - 0x28)) / 100);
}

static void drv2605_apply_base_config(uint8_t bemf_gain)
{
    rg_i2c_write_byte(haptic_addr, DRV2605_REG_MODE, DRV2605_MODE_INTTRIG);
    rg_i2c_write_byte(haptic_addr, DRV2605_REG_RTPIN, 0x00);
    rg_i2c_write_byte(haptic_addr, DRV2605_REG_WAVESEQ1, 0x01);
    rg_i2c_write_byte(haptic_addr, DRV2605_REG_WAVESEQ2, 0x00);
    rg_i2c_write_byte(haptic_addr, DRV2605_REG_OVERDRIVE, 0x00);
    rg_i2c_write_byte(haptic_addr, DRV2605_REG_SUSTAINPOS, 0x00);
    rg_i2c_write_byte(haptic_addr, DRV2605_REG_SUSTAINNEG, 0x00);
    rg_i2c_write_byte(haptic_addr, DRV2605_REG_BREAK, 0x00);
    rg_i2c_write_byte(haptic_addr, DRV2605_REG_RATEDV, DRV2605_ERM_RATEDV);
    rg_i2c_write_byte(haptic_addr, DRV2605_REG_CLAMPV, DRV2605_ERM_CLAMPV);
    rg_i2c_write_byte(haptic_addr, DRV2605_REG_FEEDBACK, (uint8_t)(DRV2605_ERM_FB_BASE | (bemf_gain & 0x03)));
    rg_i2c_write_byte(haptic_addr, DRV2605_REG_CONTROL1, DRV2605_ERM_CONTROL1);
    rg_i2c_write_byte(haptic_addr, DRV2605_REG_CONTROL2, DRV2605_ERM_CONTROL2);
    rg_i2c_write_byte(haptic_addr, DRV2605_REG_CONTROL3, DRV2605_ERM_CONTROL3);
    rg_i2c_write_byte(haptic_addr, DRV2605_REG_CONTROL4, DRV2605_ERM_CONTROL4);
    rg_i2c_write_byte(haptic_addr, DRV2605_REG_LIBRARY, haptic_library);
}

static bool drv2605_run_autocal(void)
{
    cal_in_progress = true;
    rumble_active = false;
    last_rumble_enable = 0;
    last_rumble_intensity = 0;

    rg_i2c_write_byte(haptic_addr, DRV2605_REG_GO, 0x00);
    rg_i2c_write_byte(haptic_addr, DRV2605_REG_RTPIN, 0x00);

    if (haptic_task_handle != NULL)
        vTaskDelay(pdMS_TO_TICKS(20));

    drv2605_apply_base_config(DRV2605_ERM_BEMF_DEF);
    rg_i2c_write_byte(haptic_addr, DRV2605_REG_MODE, DRV2605_MODE_AUTOCAL);
    rg_i2c_write_byte(haptic_addr, DRV2605_REG_GO, 0x01);

    bool done = false;
    for (int elapsed = 0; elapsed < 1500; elapsed += 25)
    {
        vTaskDelay(pdMS_TO_TICKS(25));
        int go = rg_i2c_read_byte(haptic_addr, DRV2605_REG_GO);
        if (go >= 0 && (go & 0x01) == 0)
        {
            done = true;
            break;
        }
    }

    bool ok = false;
    if (done)
    {
        int status = rg_i2c_read_byte(haptic_addr, DRV2605_REG_STATUS);
        if (status >= 0 && (status & 0x08) == 0) // DIAG_RESULT == 0 -> pass
        {
            int comp = rg_i2c_read_byte(haptic_addr, DRV2605_REG_AUTOCALCOMP);
            int bemf = rg_i2c_read_byte(haptic_addr, DRV2605_REG_AUTOCALBEMF);
            int fb = rg_i2c_read_byte(haptic_addr, DRV2605_REG_FEEDBACK);

            if (comp >= 0 && bemf >= 0 && fb >= 0)
            {
                uint8_t gain = (uint8_t)(fb & 0x03);
                rg_settings_set_number(NS_GLOBAL, SETTING_HAPTIC_CAL_COMP, comp);
                rg_settings_set_number(NS_GLOBAL, SETTING_HAPTIC_CAL_BEMF, bemf);
                rg_settings_set_number(NS_GLOBAL, SETTING_HAPTIC_CAL_GAIN, gain);
                rg_settings_set_number(NS_GLOBAL, SETTING_HAPTIC_CAL_OK, 1);
                rg_settings_commit();
                RG_LOGI("DRV2605L auto-cal OK (comp=0x%02X, bemf=0x%02X, gain=%u)\n",
                        (unsigned)comp, (unsigned)bemf, (unsigned)gain);
                ok = true;
            }
        }
        else
        {
            RG_LOGW("DRV2605L auto-cal failed (status=0x%02X), keeping defaults\n", (unsigned)status);
            rg_i2c_write_byte(haptic_addr, DRV2605_REG_FEEDBACK,
                              (uint8_t)(DRV2605_ERM_FB_BASE | DRV2605_ERM_BEMF_DEF));
        }
    }
    else
    {
        RG_LOGW("DRV2605L auto-cal timed out, keeping defaults\n");
        rg_i2c_write_byte(haptic_addr, DRV2605_REG_GO, 0x00);
        rg_i2c_write_byte(haptic_addr, DRV2605_REG_FEEDBACK,
                          (uint8_t)(DRV2605_ERM_FB_BASE | DRV2605_ERM_BEMF_DEF));
    }

    rg_i2c_write_byte(haptic_addr, DRV2605_REG_MODE, DRV2605_MODE_INTTRIG);
    rg_i2c_write_byte(haptic_addr, DRV2605_REG_LIBRARY, haptic_library);
    cal_in_progress = false;
    return ok;
}

static void drv2605_restore_config(void)
{
    int cal_ok = (int)rg_settings_get_number(NS_GLOBAL, SETTING_HAPTIC_CAL_OK, 0);
    if (cal_ok == 1)
    {
        uint8_t comp = (uint8_t)rg_settings_get_number(NS_GLOBAL, SETTING_HAPTIC_CAL_COMP, 0x0C);
        uint8_t bemf = (uint8_t)rg_settings_get_number(NS_GLOBAL, SETTING_HAPTIC_CAL_BEMF, 0x6C);
        uint8_t gain = (uint8_t)rg_settings_get_number(NS_GLOBAL, SETTING_HAPTIC_CAL_GAIN, DRV2605_ERM_BEMF_DEF);
        drv2605_apply_base_config(gain);
        rg_i2c_write_byte(haptic_addr, DRV2605_REG_AUTOCALCOMP, comp);
        rg_i2c_write_byte(haptic_addr, DRV2605_REG_AUTOCALBEMF, bemf);
    }
    else
    {
        drv2605_apply_base_config(DRV2605_ERM_BEMF_DEF);
    }
    rg_i2c_write_byte(haptic_addr, DRV2605_REG_LIBRARY, haptic_library);
    rg_i2c_write_byte(haptic_addr, DRV2605_REG_MODE, DRV2605_MODE_INTTRIG);
}

static bool drv2605_probe_status(uint8_t *status_out);

static void drv2605_ensure_awake(void)
{
    uint8_t lib = 0;
    uint8_t mode = 0;
    bool ok_lib = rg_i2c_read_quiet(haptic_addr, DRV2605_REG_LIBRARY, &lib, 1);
    bool ok_mode = rg_i2c_read_quiet(haptic_addr, DRV2605_REG_MODE, &mode, 1);
    if (!ok_lib || !ok_mode)
    {
        uint8_t st = 0;
        drv2605_probe_status(&st);
    }
    if (!ok_lib || !ok_mode || lib != haptic_library || (mode & DRV2605_MODE_STANDBY))
    {
        RG_LOGW("DRV2605L config restored after reset/standby (addr=0x%02X, lib=%u->%u, mode=0x%02X)\n",
                haptic_addr, (unsigned)lib, (unsigned)haptic_library, (unsigned)mode);
        drv2605_restore_config();
    }
}

static void haptic_task(void *arg)
{
    haptic_cmd_t cmd;

    while (xQueueReceive(haptic_queue, &cmd, portMAX_DELAY) == pdTRUE)
    {
        if (cmd.type == HAPTIC_CMD_STOP)
        {
            rg_i2c_write_byte(haptic_addr, DRV2605_REG_GO, 0x00);
            rg_i2c_write_byte(haptic_addr, DRV2605_REG_RTPIN, 0x00);
            rg_i2c_write_byte(haptic_addr, DRV2605_REG_MODE, DRV2605_MODE_STANDBY);
            break;
        }
        else if (cal_in_progress)
        {
            continue;
        }
        else if (cmd.type == HAPTIC_CMD_RECONF)
        {
            drv2605_restore_config();
            rumble_active = false;
        }
        else if (cmd.type == HAPTIC_CMD_SET_LIB)
        {
            rg_i2c_write_byte(haptic_addr, DRV2605_REG_LIBRARY, cmd.value);
        }
        else if (cmd.type == HAPTIC_CMD_RUMBLE)
        {
            if (cmd.enable)
            {
                drv2605_ensure_awake();
                uint8_t amp = scale_rumble_amplitude(cmd.value);
                if (amp > 0)
                {
                    rg_i2c_write_byte(haptic_addr, DRV2605_REG_MODE, DRV2605_MODE_REALTIME);
                    rg_i2c_write_byte(haptic_addr, DRV2605_REG_RTPIN, amp);
                    rumble_active = true;
                }
                else
                {
                    rg_i2c_write_byte(haptic_addr, DRV2605_REG_RTPIN, 0x00);
                    rg_i2c_write_byte(haptic_addr, DRV2605_REG_MODE, DRV2605_MODE_INTTRIG);
                    rumble_active = false;
                }
            }
            else
            {
                rg_i2c_write_byte(haptic_addr, DRV2605_REG_RTPIN, 0x00);
                rg_i2c_write_byte(haptic_addr, DRV2605_REG_MODE, DRV2605_MODE_INTTRIG);
                rumble_active = false;
            }
        }
        else if (cmd.type == HAPTIC_CMD_EFFECT)
        {
            if (!rumble_active)
            {
                drv2605_ensure_awake();
                rg_i2c_write_byte(haptic_addr, DRV2605_REG_GO, 0x00);
                rg_i2c_write_byte(haptic_addr, DRV2605_REG_MODE, DRV2605_MODE_INTTRIG);
                rg_i2c_write_byte(haptic_addr, DRV2605_REG_WAVESEQ1, cmd.value);
                rg_i2c_write_byte(haptic_addr, DRV2605_REG_WAVESEQ2, 0x00);
                rg_i2c_write_byte(haptic_addr, DRV2605_REG_GO, 0x01);
            }
        }
    }

    haptic_task_handle = NULL;
    vTaskDelete(NULL);
}

void rg_haptic_reload_settings(void)
{
    int saved_mode = (int)rg_settings_get_number(NS_GLOBAL, SETTING_HAPTIC_MODE, RG_HAPTIC_MEDIUM);
    if (saved_mode < 0 || saved_mode >= RG_HAPTIC_MODE_COUNT)
        saved_mode = RG_HAPTIC_MEDIUM;
    haptic_mode = (rg_haptic_mode_t)saved_mode;

    int saved_style = (int)rg_settings_get_number(NS_GLOBAL, SETTING_HAPTIC_STYLE, RG_HAPTIC_STYLE_SHARP);
    if (saved_style < 0 || saved_style >= RG_HAPTIC_STYLE_COUNT)
        saved_style = RG_HAPTIC_STYLE_SHARP;
    haptic_style = (rg_haptic_style_t)saved_style;

    int saved_lib = (int)rg_settings_get_number(NS_GLOBAL, SETTING_HAPTIC_LIB, HAPTIC_DEFAULT_LIB);
    if (saved_lib < 1 || saved_lib > 5)
        saved_lib = HAPTIC_DEFAULT_LIB;
    haptic_library = (uint8_t)saved_lib;
}

static bool drv2605_probe_addr(uint8_t addr, uint8_t *status_out)
{
    if (rg_i2c_read_quiet(addr, DRV2605_REG_STATUS, status_out, 1))
        return true;
    // Fallback: split write(reg) + STOP + read(1) without Repeated-START
    if (rg_i2c_write(addr, DRV2605_REG_STATUS, NULL, 0) &&
        rg_i2c_read_quiet(addr, -1, status_out, 1))
    {
        RG_LOGW("DRV2605L at 0x%02X responded via split-read (no Repeated-START)\n", addr);
        return true;
    }
    return false;
}

static bool drv2605_probe_status(uint8_t *status_out)
{
    static const uint8_t candidates[] = {RG_HAPTIC_DRV2605_ADDR, 0x5B};
    for (int attempt = 0; attempt < 3; ++attempt)
    {
        for (size_t i = 0; i < RG_COUNT(candidates); ++i)
        {
            uint8_t addr = candidates[i];
            if (!rg_i2c_probe(addr))
                continue;
            uint8_t st = 0;
            if (!drv2605_probe_addr(addr, &st))
                continue;
            uint8_t id = (st >> 5) & 0x07;
            if (id == 7 || id == 3)
            {
                haptic_addr = addr;
                *status_out = st;
                if (addr != RG_HAPTIC_DRV2605_ADDR)
                    RG_LOGI("DRV2605L detected at alternate address 0x%02X (chip ID=%u)\n", addr, id);
                return true;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    return false;
}

void rg_haptic_init(void)
{
    rg_haptic_reload_settings();

    if (!rg_i2c_init())
    {
        RG_LOGW("DRV2605L init skipped (I2C unavailable)\n");
        return;
    }

    uint8_t status = 0;
    if (!drv2605_probe_status(&status))
    {
        RG_LOGW("DRV2605L not detected at 0x%02X\n", RG_HAPTIC_DRV2605_ADDR);
        rg_i2c_scan("haptic_fail");
        haptic_available = false;
        return;
    }

    // Restore persisted auto-calibration silently, or run it once on first boot
    int cal_ok = (int)rg_settings_get_number(NS_GLOBAL, SETTING_HAPTIC_CAL_OK, 0);
    if (cal_ok == 1)
    {
        drv2605_restore_config();
        uint8_t comp = (uint8_t)rg_settings_get_number(NS_GLOBAL, SETTING_HAPTIC_CAL_COMP, 0x0C);
        uint8_t bemf = (uint8_t)rg_settings_get_number(NS_GLOBAL, SETTING_HAPTIC_CAL_BEMF, 0x6C);
        uint8_t gain = (uint8_t)rg_settings_get_number(NS_GLOBAL, SETTING_HAPTIC_CAL_GAIN, DRV2605_ERM_BEMF_DEF);
        RG_LOGI("DRV2605L restored cal (comp=0x%02X, bemf=0x%02X, gain=%u)\n",
                (unsigned)comp, (unsigned)bemf, (unsigned)(gain & 0x03));
    }
    else
    {
        drv2605_run_autocal();
    }

    if (!haptic_queue)
        haptic_queue = xQueueCreate(8, sizeof(haptic_cmd_t));

    if (!haptic_queue)
    {
        RG_LOGE("Failed to create haptic queue\n");
        return;
    }

    if (!haptic_task_handle)
    {
        if (xTaskCreatePinnedToCore(&haptic_task, "rg_haptic", 3072, NULL, RG_TASK_PRIORITY_4, &haptic_task_handle, 1) != pdPASS)
        {
            RG_LOGE("Failed to create haptic task\n");
            return;
        }
    }

    haptic_available = true;
    rumble_active = false;
    last_rumble_enable = 0;
    last_rumble_intensity = 0;
    RG_LOGI("DRV2605L ready at 0x%02X (chip ID=%u, closed-loop ERM, lib=%u, style=%d, mode=%d)\n",
            haptic_addr, (unsigned)((status >> 5) & 0x07),
            (unsigned)haptic_library, (int)haptic_style, (int)haptic_mode);
}

bool rg_haptic_reinit(void)
{
    rg_haptic_reload_settings();
    cal_in_progress = false;
    rumble_active = false;
    last_rumble_enable = 0;
    last_rumble_intensity = 0;
    last_click_time = 0;

    if (!rg_i2c_init())
    {
        RG_LOGW("DRV2605L reinit failed (I2C unavailable)\n");
        haptic_available = false;
        return false;
    }

    uint8_t status = 0;
    if (!drv2605_probe_status(&status))
    {
        RG_LOGW("DRV2605L reinit: not detected at 0x%02X\n", RG_HAPTIC_DRV2605_ADDR);
        rg_i2c_scan("haptic_fail");
        haptic_available = false;
        return false;
    }

    if ((int)rg_settings_get_number(NS_GLOBAL, SETTING_HAPTIC_CAL_OK, 0) == 1)
        drv2605_restore_config();
    else
        drv2605_run_autocal();

    if (!haptic_queue)
        haptic_queue = xQueueCreate(8, sizeof(haptic_cmd_t));
    if (!haptic_queue)
    {
        haptic_available = false;
        return false;
    }

    if (!haptic_task_handle)
    {
        if (xTaskCreatePinnedToCore(&haptic_task, "rg_haptic", 3072, NULL, RG_TASK_PRIORITY_4, &haptic_task_handle, 1) != pdPASS)
        {
            haptic_available = false;
            return false;
        }
    }

    haptic_available = true;
    RG_LOGI("DRV2605L reinitialized at 0x%02X (chip ID=%u, lib=%u, style=%d, mode=%d)\n",
            haptic_addr, (unsigned)((status >> 5) & 0x07),
            (unsigned)haptic_library, (int)haptic_style, (int)haptic_mode);
    return true;
}

void rg_haptic_deinit(void)
{
    if (!haptic_available)
        return;

    haptic_available = false;
    rumble_active = false;

    if (haptic_queue && haptic_task_handle)
    {
        haptic_cmd_t stop_cmd = {.type = HAPTIC_CMD_STOP, .value = 0, .enable = 0};
        xQueueSend(haptic_queue, &stop_cmd, pdMS_TO_TICKS(50));
        for (int i = 0; i < 20 && haptic_task_handle != NULL; ++i)
            vTaskDelay(pdMS_TO_TICKS(5));
    }

    if (haptic_queue)
    {
        vQueueDelete(haptic_queue);
        haptic_queue = NULL;
    }

    RG_LOGI("DRV2605L stopped.\n");
}

bool rg_haptic_is_available(void)
{
    return haptic_available;
}

rg_haptic_mode_t rg_haptic_get_mode(void)
{
    return haptic_mode;
}

void rg_haptic_set_mode(rg_haptic_mode_t mode)
{
    if (mode >= RG_HAPTIC_MODE_COUNT)
        mode = RG_HAPTIC_MEDIUM;
    rg_haptic_mode_t prev_mode = haptic_mode;
    haptic_mode = mode;
    rg_settings_set_number(NS_GLOBAL, SETTING_HAPTIC_MODE, (int)mode);

    if (mode == RG_HAPTIC_OFF)
    {
        if (rumble_active)
            rg_haptic_set_rumble(false, 0);
    }
    else if (!haptic_available)
    {
        rg_haptic_reinit();
    }
    else if (prev_mode == RG_HAPTIC_OFF && haptic_queue && !cal_in_progress)
    {
        haptic_cmd_t cmd = {.type = HAPTIC_CMD_RECONF, .value = 0, .enable = 1};
        xQueueSend(haptic_queue, &cmd, 0);
    }
}

rg_haptic_style_t rg_haptic_get_style(void)
{
    return haptic_style;
}

void rg_haptic_set_style(rg_haptic_style_t style)
{
    if (style >= RG_HAPTIC_STYLE_COUNT)
        style = RG_HAPTIC_STYLE_SHARP;
    haptic_style = style;
    rg_settings_set_number(NS_GLOBAL, SETTING_HAPTIC_STYLE, (int)style);
}

uint8_t rg_haptic_get_library(void)
{
    return haptic_library;
}

void rg_haptic_set_library(uint8_t library)
{
    if (library < 1 || library > 5)
        library = HAPTIC_DEFAULT_LIB;
    haptic_library = library;
    rg_settings_set_number(NS_GLOBAL, SETTING_HAPTIC_LIB, (int)library);

    if (haptic_available && haptic_queue && !cal_in_progress)
    {
        haptic_cmd_t cmd = {.type = HAPTIC_CMD_SET_LIB, .value = library, .enable = 1};
        xQueueSend(haptic_queue, &cmd, 0);
    }
}

void rg_haptic_play_effect(uint8_t waveform_id)
{
    if (!haptic_available || !haptic_queue || haptic_mode == RG_HAPTIC_OFF || rumble_active || cal_in_progress)
        return;

    haptic_cmd_t cmd = {.type = HAPTIC_CMD_EFFECT, .value = waveform_id, .enable = 1};
    xQueueSend(haptic_queue, &cmd, 0);
}

void rg_haptic_button_click(void)
{
    if (!haptic_available || !haptic_queue || haptic_mode < RG_HAPTIC_LOW || rumble_active || cal_in_progress)
        return;

    int64_t now = rg_system_timer();
    if (now - last_click_time < HAPTIC_CLICK_RATE_US)
        return;
    last_click_time = now;

    haptic_cmd_t cmd = {.type = HAPTIC_CMD_EFFECT, .value = resolve_click_waveform(), .enable = 1};
    xQueueSend(haptic_queue, &cmd, 0);
}

void rg_haptic_preview_click(void)
{
    if (!haptic_available || !haptic_queue || haptic_mode == RG_HAPTIC_OFF || rumble_active || cal_in_progress)
        return;

    haptic_cmd_t cmd = {.type = HAPTIC_CMD_EFFECT, .value = resolve_click_waveform(), .enable = 1};
    xQueueSend(haptic_queue, &cmd, 0);
}

void rg_haptic_set_rumble(bool enable, uint8_t intensity_pct)
{
    if (!haptic_available || !haptic_queue || cal_in_progress)
        return;
    if (enable && haptic_mode == RG_HAPTIC_OFF)
        return;

    uint8_t en = enable ? 1 : 0;
    uint8_t inten = en ? intensity_pct : 0;
    if (en == last_rumble_enable && inten == last_rumble_intensity)
        return;

    last_rumble_enable = en;
    last_rumble_intensity = inten;

    haptic_cmd_t cmd = {.type = HAPTIC_CMD_RUMBLE, .value = inten, .enable = en};
    xQueueSend(haptic_queue, &cmd, 0);
}

bool rg_haptic_calibrate(void)
{
    if (!haptic_available)
        return false;

    return drv2605_run_autocal();
}

#else

void rg_haptic_init(void) {}
bool rg_haptic_reinit(void) { return false; }
void rg_haptic_reload_settings(void) {}
void rg_haptic_deinit(void) {}
bool rg_haptic_is_available(void) { return false; }
rg_haptic_mode_t rg_haptic_get_mode(void) { return RG_HAPTIC_OFF; }
void rg_haptic_set_mode(rg_haptic_mode_t mode) { (void)mode; }
rg_haptic_style_t rg_haptic_get_style(void) { return RG_HAPTIC_STYLE_SHARP; }
void rg_haptic_set_style(rg_haptic_style_t style) { (void)style; }
uint8_t rg_haptic_get_library(void) { return 3; }
void rg_haptic_set_library(uint8_t library) { (void)library; }
void rg_haptic_play_effect(uint8_t waveform_id) { (void)waveform_id; }
void rg_haptic_button_click(void) {}
void rg_haptic_preview_click(void) {}
void rg_haptic_set_rumble(bool enable, uint8_t intensity_pct) { (void)enable; (void)intensity_pct; }
bool rg_haptic_calibrate(void) { return false; }

#endif
