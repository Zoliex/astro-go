#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum
{
    BOOT_ANIM_OFF = 0,
    BOOT_ANIM_COLD = 1,
    BOOT_ANIM_ALWAYS = 2,
    BOOT_ANIM_MODE_COUNT
} boot_anim_mode_t;

boot_anim_mode_t boot_anim_get_mode(void);
void boot_anim_set_mode(boot_anim_mode_t mode);
void boot_anim_play(void);

// Zero-cost RGB565-LE blit helpers reusing embedded boot animation sprites & 5x7 font
void boot_anim_blit_logo_le(uint16_t *fb_le, int fb_w, int fb_h, int dx, int dy, bool title_only);
void boot_anim_blit_saturn_le(uint16_t *fb_le, int fb_w, int fb_h, int dx, int dy, int dim256);
void boot_anim_blit_moon_le(uint16_t *fb_le, int fb_w, int fb_h, int dx, int dy, int dim256);
void boot_anim_blit_martian_le(uint16_t *fb_le, int fb_w, int fb_h, int dx, int dy, int frame);
void boot_anim_draw_text5x7_le(uint16_t *fb_le, int fb_w, int fb_h, int x, int y,
                               const char *str, uint16_t fg_le, uint16_t shadow_le, bool centered);
