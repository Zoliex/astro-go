#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum
{
    RG_HAPTIC_OFF = 0,
    RG_HAPTIC_GAME_ONLY = 1,
    RG_HAPTIC_LOW = 2,
    RG_HAPTIC_MEDIUM = 3,
    RG_HAPTIC_HIGH = 4,
    RG_HAPTIC_MODE_COUNT
} rg_haptic_mode_t;

typedef enum
{
    RG_HAPTIC_STYLE_SHARP = 0,   // Sharp Click (#6 / #5 / #4)
    RG_HAPTIC_STYLE_STRONG = 1,  // Strong Click (#3 / #2 / #1)
    RG_HAPTIC_STYLE_CRISP = 2,   // Strong Click 3/2/1 (#19 / #18 / #17)
    RG_HAPTIC_STYLE_SOFT = 3,    // Medium Click 3/2/1 (#23 / #22 / #21)
    RG_HAPTIC_STYLE_BUMP = 4,    // Soft Bump (#9 / #8 / #7)
    RG_HAPTIC_STYLE_DOUBLE = 5,  // Short Double Click Strong (#29 / #28 / #27)
    RG_HAPTIC_STYLE_COUNT
} rg_haptic_style_t;

// DRV2605L ROM ERM Library C (TS2200 Library C - default for Coin ERM) waveform IDs
typedef enum
{
    RG_HAPTIC_EFFECT_STRONG       = 1,   // Strong Click - 100%
    RG_HAPTIC_EFFECT_CLICK_STRONG = 4,   // Sharp Click - 100%
    RG_HAPTIC_EFFECT_BUMP         = 7,   // Soft Bump - 100%
    RG_HAPTIC_EFFECT_DOUBLE_CLICK = 10,  // Double Click - 100%
    RG_HAPTIC_EFFECT_TICK_MEDIUM  = 24,  // Sharp Tick 1 - 100%
    RG_HAPTIC_EFFECT_TICK_LIGHT   = 26,  // Sharp Tick 3 - 60%
} rg_haptic_effect_t;

void rg_haptic_init(void);
bool rg_haptic_reinit(void);
void rg_haptic_reload_settings(void);
void rg_haptic_deinit(void);
bool rg_haptic_is_available(void);
rg_haptic_mode_t rg_haptic_get_mode(void);
void rg_haptic_set_mode(rg_haptic_mode_t mode);
rg_haptic_style_t rg_haptic_get_style(void);
void rg_haptic_set_style(rg_haptic_style_t style);
uint8_t rg_haptic_get_library(void);
void rg_haptic_set_library(uint8_t library);
void rg_haptic_play_effect(uint8_t waveform_id);
void rg_haptic_button_click(void);
void rg_haptic_preview_click(void);
void rg_haptic_set_rumble(bool enable, uint8_t intensity_pct);
bool rg_haptic_calibrate(void);
