#include "rg_system.h"
#include "rg_input.h"

#include <stdlib.h>
#include <string.h>
#include <math.h>

#ifdef ESP_PLATFORM
#include <driver/gpio.h>
#include <driver/adc.h>
#if defined(CONFIG_IDF_TARGET_ESP32S3)
#include <hal/adc_ll.h>
#endif
// This is a lazy way to silence deprecation notices on some esp-idf versions...
// This hardcoded value is the first thing to check if something stops working!
#define ADC_ATTEN_DB_11 3
#else
#include <SDL2/SDL.h>
#endif

#if RG_BATTERY_DRIVER == 1
#include <esp_adc_cal.h>
static esp_adc_cal_characteristics_t adc_chars;
#endif

#ifdef RG_GAMEPAD_ADC_MAP
static rg_keymap_adc_t keymap_adc[] = RG_GAMEPAD_ADC_MAP;
#endif
#ifdef RG_GAMEPAD_GPIO_MAP
static rg_keymap_gpio_t keymap_gpio[] = RG_GAMEPAD_GPIO_MAP;
#endif
#ifdef RG_GAMEPAD_I2C_MAP
static rg_keymap_i2c_t keymap_i2c[] = RG_GAMEPAD_I2C_MAP;
#endif
#ifdef RG_GAMEPAD_KBD_MAP
static rg_keymap_kbd_t keymap_kbd[] = RG_GAMEPAD_KBD_MAP;
#endif
#ifdef RG_GAMEPAD_SERIAL_MAP
static rg_keymap_serial_t keymap_serial[] = RG_GAMEPAD_SERIAL_MAP;
#endif
#ifdef RG_GAMEPAD_VIRT_MAP
static rg_keymap_virt_t keymap_virt[] = RG_GAMEPAD_VIRT_MAP;
#endif
static bool input_task_running = false;
static uint32_t gamepad_state = -1; // _Atomic
static volatile uint32_t gamepad_change_seq = 0;
static uint32_t gamepad_mapped = 0;
static rg_battery_t battery_state = {0};

#define UPDATE_GLOBAL_MAP(keymap)                 \
    for (size_t i = 0; i < RG_COUNT(keymap); ++i) \
        gamepad_mapped |= keymap[i].key;          \

#ifdef ESP_PLATFORM
static inline int adc_get_raw(adc_unit_t unit, adc_channel_t channel)
{
    if (unit == ADC_UNIT_1)
    {
        return adc1_get_raw(channel);
    }
    else if (unit == ADC_UNIT_2)
    {
        int adc_raw_value = -1;
        if (adc2_get_raw(channel, ADC_WIDTH_MAX - 1, &adc_raw_value) != ESP_OK)
            RG_LOGE("ADC2 reading failed, this can happen while wifi is active.");
        return adc_raw_value;
    }
    RG_LOGE("Invalid ADC unit %d", (int)unit);
    return -1;
}

static int adc_get_filtered(adc_unit_t unit, adc_channel_t channel)
{
    int sum = 0;
    int min_v = 4096;
    int max_v = -1;
    for (int s = 0; s < 4; ++s)
    {
        int v = adc_get_raw(unit, channel);
        if (v < 0)
            return -1;
        sum += v;
        if (v < min_v) min_v = v;
        if (v > max_v) max_v = v;
    }
    return (sum - min_v - max_v) / 2;
}
#endif

#if RG_BATTERY_DRIVER == 3 /* STM32 I2C Bridge */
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
#endif

bool rg_input_read_battery_raw(rg_battery_t *out)
{
#if RG_BATTERY_DRIVER == 1 || RG_BATTERY_DRIVER == 2
    uint32_t raw_value = 0;
    bool present = true;
    bool charging = false;
#endif

#if RG_BATTERY_DRIVER == 1 /* ADC */
    for (int i = 0; i < 4; ++i)
    {
        int value = adc_get_raw(RG_BATTERY_ADC_UNIT, RG_BATTERY_ADC_CHANNEL);
        if (value < 0)
            return false;
        raw_value += esp_adc_cal_raw_to_voltage(value, &adc_chars);
    }
    raw_value /= 4;
#elif RG_BATTERY_DRIVER == 2 /* I2C */
    uint8_t data[5];
    if (!rg_i2c_read(0x20, -1, &data, 5))
        return false;
    raw_value = data[4];
    charging = data[4] == 255;
#elif RG_BATTERY_DRIVER == 3 /* STM32 I2C Bridge */
    uint8_t data[8];
    if (!rg_i2c_read_quiet(RG_STM32_I2C_ADDR, RG_STM32_REG_BATTERY, data, sizeof(data)))
        return false;
    if (data[0] != 0xA5 || data[1] != 0x01 || data[3] > 100 || crc8_smbus(data, 7) != data[7])
    {
        RG_LOGD("Invalid STM32 battery frame: %02X %02X %02X %02X %02X %02X %02X %02X\n",
                data[0], data[1], data[2], data[3], data[4], data[5], data[6], data[7]);
        return false;
    }
    if (!out)
        return true;

    bool charging = rg_system_usb_data_connected();
    float level = (float)data[3] + (float)data[6] / 256.f;
    float volts = (float)((uint16_t)data[4] | ((uint16_t)data[5] << 8)) * 0.001f;
    *out = (rg_battery_t){
        .level = RG_MAX(0.f, RG_MIN(100.f, level)),
        .volts = volts,
        .present = (data[2] & 0x01) != 0,
        .charging = charging,
        .low_alert = (data[2] & (0x04 | 0x20)) != 0,
        .critical_alert = (data[2] & 0x08) != 0,
        .shutdown_pending = (data[2] & 0x10) != 0,
    };
    return true;
#else
    return false;
#endif

#if RG_BATTERY_DRIVER == 1 || RG_BATTERY_DRIVER == 2
    if (!out)
        return true;

    *out = (rg_battery_t){
        .level = RG_MAX(0.f, RG_MIN(100.f, RG_BATTERY_CALC_PERCENT(raw_value))),
        .volts = RG_BATTERY_CALC_VOLTAGE(raw_value),
        .present = present,
        .charging = charging,
    };
    return true;
#endif
}

bool rg_input_read_gamepad_raw(uint32_t *out)
{
    uint32_t state = 0;

#if defined(RG_GAMEPAD_ADC_MAP)
    static int prev_adc_values[RG_COUNT(keymap_adc)];
    static bool adc_prev_init = false;
    if (!adc_prev_init)
    {
        for (size_t i = 0; i < RG_COUNT(keymap_adc); ++i)
            prev_adc_values[i] = -1;
        adc_prev_init = true;
    }

    int ch_units[RG_COUNT(keymap_adc)];
    int ch_nums[RG_COUNT(keymap_adc)];
    int ch_vals[RG_COUNT(keymap_adc)];
    size_t ch_count = 0;

    for (size_t i = 0; i < RG_COUNT(keymap_adc); ++i)
    {
        const rg_keymap_adc_t *mapping = &keymap_adc[i];
        size_t idx = 0;
        while (idx < ch_count && !(ch_units[idx] == mapping->unit && ch_nums[idx] == mapping->channel))
            idx++;
        if (idx == ch_count)
        {
            ch_units[ch_count] = mapping->unit;
            ch_nums[ch_count] = mapping->channel;
            ch_vals[ch_count] = adc_get_filtered(mapping->unit, mapping->channel);
            ch_count++;
        }

        int value = ch_vals[idx];
        int prev = prev_adc_values[idx];
        if (value >= 0 && prev >= 0 && abs(value - prev) < RG_GAMEPAD_ADC_FILTER_WINDOW)
        {
            if (value >= mapping->min && value <= mapping->max)
                state |= mapping->key;
        }
    }

    for (size_t idx = 0; idx < ch_count; ++idx)
    {
        if (ch_vals[idx] >= 0)
            prev_adc_values[idx] = ch_vals[idx];
    }
#endif

#if defined(RG_GAMEPAD_GPIO_MAP)
    for (size_t i = 0; i < RG_COUNT(keymap_gpio); ++i)
    {
        const rg_keymap_gpio_t *mapping = &keymap_gpio[i];
        if (gpio_get_level(mapping->num) == mapping->level)
            state |= mapping->key;
    }
#endif

#if defined(RG_GAMEPAD_I2C_MAP)
    uint32_t buttons = 0;
#if defined(RG_I2C_GPIO_DRIVER)
    int data0 = rg_i2c_gpio_read_port(0), data1 = rg_i2c_gpio_read_port(1);
    if (data0 > -1) // && data1 > -1)
    {
        buttons = (data1 << 8) | (data0);
#elif defined(RG_TARGET_T_DECK_PLUS)
    uint8_t data[5];
    if (rg_i2c_read(T_DECK_KBD_ADDRESS, -1, &data, 5))
    {
        buttons = ((data[0] << 25) | (data[1] << 18) | (data[2] << 11) | ((data[3] & 0xF8) << 4) | (data[4]));
#else
    uint8_t data[5];
    if (rg_i2c_read(RG_I2C_GPIO_ADDR, -1, &data, 5))
    {
        buttons = (data[2] << 8) | (data[1]);
#endif
        for (size_t i = 0; i < RG_COUNT(keymap_i2c); ++i)
        {
            const rg_keymap_i2c_t *mapping = &keymap_i2c[i];
            if (((buttons >> mapping->num) & 1) == mapping->level)
                state |= mapping->key;
        }
    }
#endif

#if defined(RG_GAMEPAD_KBD_MAP)
#ifdef RG_TARGET_SDL2
    int numkeys = 0;
    const uint8_t *keys = SDL_GetKeyboardState(&numkeys);
    for (size_t i = 0; i < RG_COUNT(keymap_kbd); ++i)
    {
        const rg_keymap_kbd_t *mapping = &keymap_kbd[i];
        if (mapping->src < 0 || mapping->src >= numkeys)
            continue;
        if (keys[mapping->src])
            state |= mapping->key;
    }
#else
#warning "not implemented"
#endif
#endif

#if defined(RG_GAMEPAD_SERIAL_MAP)
    gpio_set_level(RG_GPIO_GAMEPAD_LATCH, 0);
    rg_usleep(5);
    gpio_set_level(RG_GPIO_GAMEPAD_LATCH, 1);
    rg_usleep(1);
    uint32_t buttons = 0;
    for (int i = 0; i < 16; i++)
    {
        buttons |= gpio_get_level(RG_GPIO_GAMEPAD_DATA) << (15 - i);
        gpio_set_level(RG_GPIO_GAMEPAD_CLOCK, 0);
        rg_usleep(1);
        gpio_set_level(RG_GPIO_GAMEPAD_CLOCK, 1);
        rg_usleep(1);
    }
    for (size_t i = 0; i < RG_COUNT(keymap_serial); ++i)
    {
        const rg_keymap_serial_t *mapping = &keymap_serial[i];
        if (((buttons >> mapping->num) & 1) == mapping->level)
            state |= mapping->key;
    }
#endif

#if defined(RG_GAMEPAD_VIRT_MAP)
    for (size_t i = 0; i < RG_COUNT(keymap_virt); ++i)
    {
        if ((state & keymap_virt[i].src) == keymap_virt[i].src)
            state = (state & ~keymap_virt[i].src) | keymap_virt[i].key;
    }
#endif

    if (out)
        *out = state;
    return true;
}

static void input_task(void *arg)
{
    uint8_t debounce[RG_KEY_COUNT];
    uint32_t local_gamepad_state = 0;
    uint32_t prev_gamepad_state = 0;
    bool first_poll = true;
    uint32_t state;
    int64_t next_battery_update = 0;

    // Start the task with debounce history full to allow a button held during boot to be detected
    memset(debounce, 0xFF, sizeof(debounce));
    input_task_running = true;

    while (input_task_running)
    {
        if (rg_input_read_gamepad_raw(&state))
        {
            for (int i = 0; i < RG_KEY_COUNT; ++i)
            {
                uint32_t val = ((debounce[i] << 1) | ((state >> i) & 1));
                debounce[i] = val & 0xFF;

                if ((val & ((1 << RG_GAMEPAD_DEBOUNCE_PRESS) - 1)) == ((1 << RG_GAMEPAD_DEBOUNCE_PRESS) - 1))
                {
                    local_gamepad_state |= (1 << i); // Pressed
                }
                else if ((val & ((1 << RG_GAMEPAD_DEBOUNCE_RELEASE) - 1)) == 0)
                {
                    local_gamepad_state &= ~(1 << i); // Released
                }
            }
            if (!first_poll && local_gamepad_state != prev_gamepad_state)
            {
                gamepad_change_seq++;
                if ((local_gamepad_state & ~prev_gamepad_state) != 0)
                    rg_haptic_button_click();
            }
            prev_gamepad_state = local_gamepad_state;
            first_poll = false;
            gamepad_state = local_gamepad_state;

            // Handle dedicated Volume Up / Down buttons with hold-to-repeat
            static int64_t next_vol_repeat = 0;
            static int64_t commit_volume_at = 0;
            static uint32_t last_vol_state = 0;
            uint32_t vol_state = local_gamepad_state & (RG_KEY_VOL_UP | RG_KEY_VOL_DOWN);

            if (vol_state != 0 && rg_audio_get_driver() != NULL)
            {
                int64_t now = rg_system_timer();
                if (vol_state != last_vol_state || now >= next_vol_repeat)
                {
                    int cur_vol = rg_audio_get_volume();
                    if ((vol_state & (RG_KEY_VOL_UP | RG_KEY_VOL_DOWN)) == RG_KEY_VOL_UP)
                        rg_audio_set_volume(cur_vol + 5);
                    else if ((vol_state & (RG_KEY_VOL_UP | RG_KEY_VOL_DOWN)) == RG_KEY_VOL_DOWN)
                        rg_audio_set_volume(cur_vol - 5);

                    next_vol_repeat = now + (vol_state != last_vol_state ? 350000 : 120000);
                    last_vol_state = vol_state;
                    commit_volume_at = now + 2000000;
                }
            }
            else if (vol_state == 0)
            {
                last_vol_state = 0;
            }

            if (commit_volume_at && rg_system_timer() >= commit_volume_at)
            {
                rg_settings_commit();
                commit_volume_at = 0;
            }
        }

        if (rg_system_timer() >= next_battery_update)
        {
            static int battery_fail_count = 0;
            rg_battery_t temp = {0};
            if (rg_input_read_battery_raw(&temp))
            {
                battery_fail_count = 0;
                if (battery_state.present && temp.present)
                {
                    if (fabsf(battery_state.level - temp.level) < RG_BATTERY_UPDATE_THRESHOLD)
                        temp.level = battery_state.level;
                    if (fabsf(battery_state.volts - temp.volts) < RG_BATTERY_UPDATE_THRESHOLD_VOLT)
                        temp.volts = battery_state.volts;
                }
                battery_state = temp;
            }
            else if (++battery_fail_count >= 3)
            {
                battery_state = (rg_battery_t){0};
            }
            next_battery_update = rg_system_timer() + 2 * 1000000; // update every 2 seconds
        }

        rg_task_delay(10);
    }

    input_task_running = false;
    gamepad_state = -1;
}

void rg_input_init(void)
{
    RG_ASSERT(!input_task_running, "Input already initialized!");

#if defined(RG_GAMEPAD_ADC_MAP)
    RG_LOGI("Initializing ADC gamepad driver...");
#if defined(CONFIG_IDF_TARGET_ESP32S3)
    // Clear wedged RTC SAR ADC FSM if CPU reset happened mid-conversion (USB/SW reset does not reset RTC domain)
    adc_ll_rtc_reset();
#endif
    adc1_config_width(ADC_WIDTH_MAX - 1);
    int seen_units[RG_COUNT(keymap_adc)];
    int seen_ch[RG_COUNT(keymap_adc)];
    size_t seen_count = 0;
    for (size_t i = 0; i < RG_COUNT(keymap_adc); ++i)
    {
        const rg_keymap_adc_t *mapping = &keymap_adc[i];
        bool already = false;
        for (size_t j = 0; j < seen_count; ++j)
        {
            if (seen_units[j] == mapping->unit && seen_ch[j] == mapping->channel)
            {
                already = true;
                break;
            }
        }
        if (already)
            continue;
        seen_units[seen_count] = mapping->unit;
        seen_ch[seen_count] = mapping->channel;
        seen_count++;

        if (mapping->unit == ADC_UNIT_1)
            adc1_config_channel_atten(mapping->channel, mapping->atten);
        else if (mapping->unit == ADC_UNIT_2)
            adc2_config_channel_atten(mapping->channel, mapping->atten);
        else
        {
            RG_LOGE("Invalid ADC unit %d!", (int)mapping->unit);
            continue;
        }
        RG_LOGI("ADC ch%d idle=%d\n", (int)mapping->channel, adc_get_filtered(mapping->unit, mapping->channel));
    }
    UPDATE_GLOBAL_MAP(keymap_adc);
#endif

#if defined(RG_GAMEPAD_GPIO_MAP)
    RG_LOGI("Initializing GPIO gamepad driver...");
    for (size_t i = 0; i < RG_COUNT(keymap_gpio); ++i)
    {
        const rg_keymap_gpio_t *mapping = &keymap_gpio[i];
        gpio_config_t cfg = {
            .pin_bit_mask = 1ULL << mapping->num,
            .mode = GPIO_MODE_INPUT,
            .pull_up_en = mapping->pullup ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE,
            .pull_down_en = mapping->pulldown ? GPIO_PULLDOWN_ENABLE : GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        gpio_config(&cfg);
    }
    UPDATE_GLOBAL_MAP(keymap_gpio);
#endif

#if defined(RG_GAMEPAD_I2C_MAP)
    RG_LOGI("Initializing I2C gamepad driver...");
    rg_i2c_init();
#if defined(RG_I2C_GPIO_DRIVER)
    for (size_t i = 0; i < RG_COUNT(keymap_i2c); ++i)
    {
        const rg_keymap_i2c_t *mapping = &keymap_i2c[i];
        if (mapping->pullup)
            rg_i2c_gpio_set_direction(mapping->num, RG_GPIO_INPUT_PULLUP);
        else
            rg_i2c_gpio_set_direction(mapping->num, RG_GPIO_INPUT);
    }
#elif defined(RG_TARGET_T_DECK_PLUS)
    rg_i2c_write_byte(T_DECK_KBD_ADDRESS, -1, T_DECK_KBD_MODE_RAW_CMD);
#endif
    UPDATE_GLOBAL_MAP(keymap_i2c);
#endif

#if defined(RG_GAMEPAD_KBD_MAP)
    RG_LOGI("Initializing KBD gamepad driver...");
    UPDATE_GLOBAL_MAP(keymap_kbd);
#endif

#if defined(RG_GAMEPAD_SERIAL_MAP)
    RG_LOGI("Initializing SERIAL gamepad driver...");
    gpio_set_direction(RG_GPIO_GAMEPAD_CLOCK, GPIO_MODE_OUTPUT);
    gpio_set_direction(RG_GPIO_GAMEPAD_LATCH, GPIO_MODE_OUTPUT);
    gpio_set_direction(RG_GPIO_GAMEPAD_DATA, GPIO_MODE_INPUT);
    gpio_set_level(RG_GPIO_GAMEPAD_LATCH, 0);
    gpio_set_level(RG_GPIO_GAMEPAD_CLOCK, 1);
    UPDATE_GLOBAL_MAP(keymap_serial);
#endif

#if defined(RG_GAMEPAD_VIRT_MAP)
    UPDATE_GLOBAL_MAP(keymap_virt);
#endif


#if RG_BATTERY_DRIVER == 1 /* ADC */
    RG_LOGI("Initializing ADC battery driver...");
    if (RG_BATTERY_ADC_UNIT == ADC_UNIT_1)
    {
        adc1_config_width(ADC_WIDTH_MAX - 1); // there is no adc2_config_width
        adc1_config_channel_atten(RG_BATTERY_ADC_CHANNEL, ADC_ATTEN_DB_11);
        esp_adc_cal_characterize(ADC_UNIT_1, ADC_ATTEN_DB_11, ADC_WIDTH_MAX - 1, 1100, &adc_chars);
    }
    else if (RG_BATTERY_ADC_UNIT == ADC_UNIT_2)
    {
        adc2_config_channel_atten(RG_BATTERY_ADC_CHANNEL, ADC_ATTEN_DB_11);
        esp_adc_cal_characterize(ADC_UNIT_2, ADC_ATTEN_DB_11, ADC_WIDTH_MAX - 1, 1100, &adc_chars);
    }
    else
    {
        RG_LOGE("Only ADC1 and ADC2 are supported for ADC battery driver!");
    }
#endif

    // The first read returns bogus data in some drivers, waste it.
    rg_input_read_gamepad_raw(NULL);

    // Start background polling
    rg_task_create("rg_input", &input_task, NULL, 3 * 1024, RG_TASK_PRIORITY_6, 1);
    while (gamepad_state == -1)
        rg_task_yield();
    RG_LOGI("Input ready. state=" PRINTF_BINARY_16 "\n", PRINTF_BINVAL_16(gamepad_state));
}

void rg_input_deinit(void)
{
    input_task_running = false;
    // while (gamepad_state != -1)
    //     rg_task_yield();
    RG_LOGI("Input terminated.\n");
}

bool rg_input_key_is_present(rg_key_t mask)
{
    return (gamepad_mapped & mask) == mask;
}

uint32_t rg_input_read_gamepad(void)
{
#ifdef RG_TARGET_SDL2
    SDL_PumpEvents();
#endif
    return gamepad_state;
}

uint32_t rg_input_get_change_seq(void)
{
    return gamepad_change_seq;
}

bool rg_input_key_is_pressed(rg_key_t mask)
{
    return (bool)(rg_input_read_gamepad() & mask);
}

bool rg_input_wait_for_key(rg_key_t mask, bool pressed, int timeout_ms)
{
    int64_t expiration = timeout_ms < 0 ? INT64_MAX : (rg_system_timer() + timeout_ms * 1000);
    while (rg_input_key_is_pressed(mask) != pressed)
    {
        if (rg_system_timer() > expiration)
            return false;
        rg_task_delay(10);
    }
    return true;
}

rg_battery_t rg_input_read_battery(void)
{
    rg_battery_t state = battery_state;
#if RG_BATTERY_DRIVER == 3
    state.charging = rg_system_usb_data_connected();
    if (state.charging)
    {
        state.low_alert = false;
        state.critical_alert = false;
        state.shutdown_pending = false;
    }
#endif
    return state;
}

const char *rg_input_get_key_name(rg_key_t key)
{
    switch (key)
    {
    case RG_KEY_UP: return "Up";
    case RG_KEY_RIGHT: return "Right";
    case RG_KEY_DOWN: return "Down";
    case RG_KEY_LEFT: return "Left";
    case RG_KEY_SELECT: return "Select";
    case RG_KEY_START: return "Start";
    case RG_KEY_MENU: return "Menu";
    case RG_KEY_OPTION: return "Option";
    case RG_KEY_A: return "A";
    case RG_KEY_B: return "B";
    case RG_KEY_X: return "X";
    case RG_KEY_Y: return "Y";
    case RG_KEY_L: return "Left Shoulder";
    case RG_KEY_R: return "Right Shoulder";
    case RG_KEY_VOL_UP: return "Volume Up";
    case RG_KEY_VOL_DOWN: return "Volume Down";
    case RG_KEY_NONE: return "None";
    default: return "Unknown";
    }
}
