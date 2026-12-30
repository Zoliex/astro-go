#include <rg_system.h>
#include <lodepng.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifdef ESP_PLATFORM
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#endif

#include "ble_companion.h"
#include "boot_anim.h"
#include "boot_anim_assets.h"

#define SETTING_BOOT_ANIM "BootAnim"
#define BOOT_OVERRIDE_DIR RG_BASE_PATH "/boot"

// Retro virtual canvas 160x120 upscaled 2x2 to 320x240
#define CW 160
#define CH 120
#define FBW 320
#define FBH 240
#define FRAME_US 33333 // 30 FPS

#define LOGO_HOLD_END_MS  8000  // Stylized ASTROGO held at center y=36 until 8.0 s
#define LOGO_GLIDE_END_MS 8500  // Smooth upward glide y=36 -> y=10 (8.0..8.5 s)
#define POST_A_TOTAL_MS   10800 // Combined finale + faded-in "Démarrage" -> Launcher

#ifndef M_PI
#define M_PI 3.14159265358979323846f
#endif

static inline uint16_t col565be(uint8_t r, uint8_t g, uint8_t b)
{
    uint16_t v = ((uint16_t)(r & 0xF8) << 8) | ((uint16_t)(g & 0xFC) << 3) | (b >> 3);
    return (uint16_t)((v << 8) | (v >> 8));
}

static inline uint16_t dim565be(uint16_t cbe, int scale256)
{
    if (scale256 >= 255)
        return cbe;
    if (scale256 <= 0)
        return 0;
    uint16_t v = (uint16_t)((cbe << 8) | (cbe >> 8));
    uint32_t r = ((v >> 11) & 0x1F) * (uint32_t)scale256 >> 8;
    uint32_t g = ((v >> 5) & 0x3F) * (uint32_t)scale256 >> 8;
    uint32_t b = (v & 0x1F) * (uint32_t)scale256 >> 8;
    uint16_t out = (uint16_t)((r << 11) | (g << 5) | b);
    return (uint16_t)((out << 8) | (out >> 8));
}

static inline uint16_t blend565be(uint16_t bg_be, uint16_t fg_be, int alpha256)
{
    if (alpha256 >= 255)
        return fg_be;
    if (alpha256 <= 0)
        return bg_be;
    uint16_t b = (uint16_t)((bg_be << 8) | (bg_be >> 8));
    uint16_t f = (uint16_t)((fg_be << 8) | (fg_be >> 8));
    int inv = 256 - alpha256;
    uint32_t r = (((b >> 11) & 0x1F) * (uint32_t)inv + ((f >> 11) & 0x1F) * (uint32_t)alpha256) >> 8;
    uint32_t g = (((b >> 5) & 0x3F) * (uint32_t)inv + ((f >> 5) & 0x3F) * (uint32_t)alpha256) >> 8;
    uint32_t bl = ((b & 0x1F) * (uint32_t)inv + (f & 0x1F) * (uint32_t)alpha256) >> 8;
    uint16_t out = (uint16_t)((r << 11) | (g << 5) | bl);
    return (uint16_t)((out << 8) | (out >> 8));
}

// =========================================================================
// Sprite grid loader (built-in static grid or SD /sd/retro-go/boot/*.png)
// =========================================================================

typedef struct
{
    int frame_w;
    int frame_h;
    int num_frames;
    uint16_t *rgb565_be;
    uint8_t *alpha;
} rt_grid_t;

static void free_grid(rt_grid_t *g)
{
    free(g->rgb565_be);
    free(g->alpha);
    memset(g, 0, sizeof(*g));
}

static bool load_grid_from_static(rt_grid_t *dst, const boot_static_grid_t *src)
{
    size_t sheet_w = (size_t)src->frame_w * (size_t)src->num_frames;
    size_t count = sheet_w * (size_t)src->frame_h;
    dst->rgb565_be = rg_alloc(count * sizeof(uint16_t), MEM_SLOW);
    dst->alpha = rg_alloc(count, MEM_SLOW);
    if (!dst->rgb565_be || !dst->alpha)
    {
        free_grid(dst);
        return false;
    }
    dst->frame_w = src->frame_w;
    dst->frame_h = src->frame_h;
    dst->num_frames = src->num_frames;
    for (size_t i = 0; i < count; ++i)
    {
        uint8_t idx = src->pixels[i];
        if (idx == 0 || idx > src->palette_len)
        {
            dst->rgb565_be[i] = 0;
            dst->alpha[i] = 0;
        }
        else
        {
            dst->rgb565_be[i] = src->palette_be[idx - 1];
            dst->alpha[i] = 255;
        }
    }
    return true;
}

static bool load_grid_override_or_static(rt_grid_t *dst, const char *filename, const boot_static_grid_t *fallback)
{
    memset(dst, 0, sizeof(*dst));

    if (rg_storage_ready())
    {
        char path[128];
        snprintf(path, sizeof(path), "%s/%s", BOOT_OVERRIDE_DIR, filename);
        void *file_data = NULL;
        size_t file_len = 0;
        if (rg_storage_read_file(path, &file_data, &file_len, 0) && file_data && file_len > 24)
        {
            unsigned pw = 0, ph = 0;
            unsigned char *rgba = NULL;
            unsigned err = lodepng_decode32(&rgba, &pw, &ph, (const unsigned char *)file_data, file_len);
            free(file_data);

            if (err == 0 && rgba && pw > 0 && ph > 0)
            {
                int nf = fallback->num_frames;
                int fw = (int)pw / nf;
                int fh = (int)ph;
                if (fw >= 1 && fh >= 1 && fw <= CW && fh <= CH && (int)pw == fw * nf)
                {
                    size_t count = (size_t)pw * (size_t)ph;
                    dst->rgb565_be = rg_alloc(count * sizeof(uint16_t), MEM_SLOW);
                    dst->alpha = rg_alloc(count, MEM_SLOW);
                    if (dst->rgb565_be && dst->alpha)
                    {
                        dst->frame_w = fw;
                        dst->frame_h = fh;
                        dst->num_frames = nf;
                        for (size_t i = 0; i < count; ++i)
                        {
                            const unsigned char *p = rgba + i * 4;
                            uint8_t r = p[0], g = p[1], b = p[2], a = p[3];
                            if (a < 128 || (r > 245 && g < 15 && b > 245))
                            {
                                dst->rgb565_be[i] = 0;
                                dst->alpha[i] = 0;
                            }
                            else
                            {
                                dst->rgb565_be[i] = col565be(r, g, b);
                                dst->alpha[i] = 255;
                            }
                        }
                        free(rgba);
                        RG_LOGI("Loaded SD boot grid '%s' (%d frames x %dx%d)\n", path, nf, fw, fh);
                        return true;
                    }
                    free_grid(dst);
                }
                else
                {
                    RG_LOGW("SD boot grid '%s' invalid dims (%ux%u, expected %d frames)\n", path, pw, ph, nf);
                }
                free(rgba);
            }
            else
            {
                RG_LOGW("Failed to decode boot grid '%s' (err=%u)\n", path, err);
                free(rgba);
            }
        }
        else if (file_data)
        {
            free(file_data);
        }
    }

    return load_grid_from_static(dst, fallback);
}

static void blit_grid_frame(uint16_t *fb, const rt_grid_t *g, int frame_idx, int dx, int dy)
{
    if (!g->rgb565_be || !g->alpha || g->num_frames <= 0)
        return;
    if (frame_idx < 0)
        frame_idx = 0;
    else if (frame_idx >= g->num_frames)
        frame_idx = g->num_frames - 1;

    int sheet_w = g->frame_w * g->num_frames;
    int sx_base = frame_idx * g->frame_w;
    int x0 = RG_MAX(0, dx);
    int y0 = RG_MAX(0, dy);
    int x1 = RG_MIN(CW, dx + g->frame_w);
    int y1 = RG_MIN(CH, dy + g->frame_h);

    for (int y = y0; y < y1; ++y)
    {
        int sy = y - dy;
        const uint16_t *srow = g->rgb565_be + sy * sheet_w + sx_base;
        const uint8_t *arow = g->alpha + sy * sheet_w + sx_base;
        uint16_t *drow = fb + y * CW;
        for (int x = x0; x < x1; ++x)
        {
            int sx = x - dx;
            if (arow[sx])
                drow[x] = srow[sx];
        }
    }
}

// =========================================================================
// Audio playback task (SD /sd/retro-go/boot/boot.wav or built-in IMA-ADPCM)
// =========================================================================

static const int8_t ima_index_table[16] = {
    -1, -1, -1, -1, 2, 4, 6, 8,
    -1, -1, -1, -1, 2, 4, 6, 8,
};

static const int16_t ima_step_table[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17,
    19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
    130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
    337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
    2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
    5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
    15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767,
};

static volatile bool audio_stop = false;
static volatile bool audio_finished = true;
static uint8_t *sd_wav_buf = NULL;
static size_t sd_wav_len = 0;

static inline int16_t ima_decode_nibble(uint8_t nibble, int32_t *predictor, int32_t *step_index)
{
    int32_t step = ima_step_table[*step_index];
    int32_t diff = step >> 3;
    if (nibble & 4)
        diff += step;
    if (nibble & 2)
        diff += step >> 1;
    if (nibble & 1)
        diff += step >> 2;
    *predictor += (nibble & 8) ? -diff : diff;
    if (*predictor > 32767)
        *predictor = 32767;
    else if (*predictor < -32768)
        *predictor = -32768;

    *step_index += ima_index_table[nibble & 0x0F];
    if (*step_index < 0)
        *step_index = 0;
    else if (*step_index > 88)
        *step_index = 88;
    return (int16_t)(*predictor);
}

static bool parse_wav_pcm16(const uint8_t *data, size_t len, const uint8_t **pcm_out,
                            size_t *pcm_frames, uint32_t *sr_out, uint16_t *ch_out)
{
    if (!data || len < 44)
        return false;
    if (memcmp(data, "RIFF", 4) != 0 || memcmp(data + 8, "WAVE", 4) != 0)
        return false;

    bool has_fmt = false, has_data = false;
    uint16_t audio_fmt = 0, channels = 0, bits = 0;
    uint32_t sr = 0, data_sz = 0;
    const uint8_t *pcm = NULL;

    size_t pos = 12;
    while (pos + 8 <= len)
    {
        uint32_t chunk_sz = (uint32_t)data[pos + 4] | ((uint32_t)data[pos + 5] << 8) |
                            ((uint32_t)data[pos + 6] << 16) | ((uint32_t)data[pos + 7] << 24);
        const uint8_t *body = data + pos + 8;
        if (pos + 8 + chunk_sz > len)
            chunk_sz = (uint32_t)(len - (pos + 8));

        if (memcmp(data + pos, "fmt ", 4) == 0 && chunk_sz >= 16)
        {
            audio_fmt = (uint16_t)(body[0] | (body[1] << 8));
            channels = (uint16_t)(body[2] | (body[3] << 8));
            sr = (uint32_t)body[4] | ((uint32_t)body[5] << 8) |
                 ((uint32_t)body[6] << 16) | ((uint32_t)body[7] << 24);
            bits = (uint16_t)(body[14] | (body[15] << 8));
            has_fmt = true;
        }
        else if (memcmp(data + pos, "data", 4) == 0)
        {
            pcm = body;
            data_sz = chunk_sz;
            has_data = true;
        }
        pos += 8 + chunk_sz + (chunk_sz & 1);
    }

    if (!has_fmt || !has_data)
        return false;
    if (audio_fmt != 1 || bits != 16 || (channels != 1 && channels != 2) || sr < 8000 || sr > 48000)
        return false;

    *pcm_out = pcm;
    *pcm_frames = data_sz / (size_t)(channels * 2);
    *sr_out = sr;
    *ch_out = channels;
    return (*pcm_frames > 0);
}

static void boot_audio_task(void *arg)
{
    int out_sr = rg_audio_get_sample_rate();
    if (out_sr <= 0)
        out_sr = 32000;

    rg_audio_frame_t chunk[256];
    const uint8_t *wav_pcm = NULL;
    size_t wav_frames = 0;
    uint32_t wav_sr = 0;
    uint16_t wav_ch = 0;

    if (sd_wav_buf && parse_wav_pcm16(sd_wav_buf, sd_wav_len, &wav_pcm, &wav_frames, &wav_sr, &wav_ch))
    {
        double pos = 0.0;
        double step = (double)wav_sr / (double)out_sr;
        const int16_t *s16 = (const int16_t *)wav_pcm;

        while (!audio_stop && pos < (double)wav_frames)
        {
            size_t filled = 0;
            while (filled < 256 && pos < (double)wav_frames)
            {
                size_t i0 = (size_t)pos;
                size_t i1 = (i0 + 1 < wav_frames) ? (i0 + 1) : i0;
                int32_t frac = (int32_t)((pos - (double)i0) * 256.0);
                int16_t l0 = s16[i0 * wav_ch];
                int16_t l1 = s16[i1 * wav_ch];
                int16_t r0 = (wav_ch == 2) ? s16[i0 * 2 + 1] : l0;
                int16_t r1 = (wav_ch == 2) ? s16[i1 * 2 + 1] : l1;
                chunk[filled].left = (int16_t)((l0 * (256 - frac) + l1 * frac) >> 8);
                chunk[filled].right = (int16_t)((r0 * (256 - frac) + r1 * frac) >> 8);
                filled++;
                pos += step;
            }
            if (filled < 256)
                memset(&chunk[filled], 0, (256 - filled) * sizeof(rg_audio_frame_t));
            rg_audio_submit(chunk, 256);
        }
    }
    else
    {
        int32_t predictor = 0, step_index = 0;
        uint32_t byte_pos = 0, decoded = 0;
        bool use_high = false;
        int16_t s_prev = 0, s_curr = 0;
        double step = (double)BOOT_AUDIO_SAMPLE_RATE / (double)out_sr;
        double frac_pos = 1.0;

        while (!audio_stop && decoded < BOOT_AUDIO_NUM_SAMPLES)
        {
            size_t filled = 0;
            while (filled < 256 && decoded < BOOT_AUDIO_NUM_SAMPLES)
            {
                while (frac_pos >= 1.0 && decoded < BOOT_AUDIO_NUM_SAMPLES)
                {
                    frac_pos -= 1.0;
                    s_prev = s_curr;
                    uint8_t nib = 0;
                    if (byte_pos < boot_audio_adpcm_len)
                    {
                        if (!use_high)
                        {
                            nib = boot_audio_adpcm[byte_pos] & 0x0F;
                            use_high = true;
                        }
                        else
                        {
                            nib = (boot_audio_adpcm[byte_pos] >> 4) & 0x0F;
                            use_high = false;
                            byte_pos++;
                        }
                    }
                    s_curr = ima_decode_nibble(nib, &predictor, &step_index);
                    decoded++;
                }
                int32_t frac = (int32_t)(frac_pos * 256.0);
                int16_t sample = (int16_t)((s_prev * (256 - frac) + s_curr * frac) >> 8);
                chunk[filled].left = sample;
                chunk[filled].right = sample;
                filled++;
                frac_pos += step;
            }
            if (filled < 256)
                memset(&chunk[filled], 0, (256 - filled) * sizeof(rg_audio_frame_t));
            rg_audio_submit(chunk, 256);
        }
    }

    memset(chunk, 0, sizeof(chunk));
    rg_audio_submit(chunk, 256);
    audio_finished = true;
#ifdef ESP_PLATFORM
    vTaskDelete(NULL);
#endif
}

// =========================================================================
// Software 160x120 drawing primitives & crisp retro bitmap fonts
// =========================================================================

static inline void put_px(uint16_t *fb, int x, int y, uint16_t col_be)
{
    if ((unsigned)x < CW && (unsigned)y < CH)
        fb[y * CW + x] = col_be;
}

static inline void put_px_alpha(uint16_t *fb, int x, int y, uint16_t col_be, int alpha256)
{
    if ((unsigned)x < CW && (unsigned)y < CH && alpha256 > 0)
        fb[y * CW + x] = blend565be(fb[y * CW + x], col_be, alpha256);
}

static void fill_rect(uint16_t *fb, int x, int y, int w, int h, uint16_t col_be)
{
    int x0 = RG_MAX(0, x);
    int y0 = RG_MAX(0, y);
    int x1 = RG_MIN(CW, x + w);
    int y1 = RG_MIN(CH, y + h);
    for (int py = y0; py < y1; ++py)
    {
        uint16_t *row = fb + py * CW;
        for (int px = x0; px < x1; ++px)
            row[px] = col_be;
    }
}

static void fill_circle(uint16_t *fb, int cx, int cy, int r, uint16_t col_be)
{
    if (r <= 0)
    {
        put_px(fb, cx, cy, col_be);
        return;
    }
    int r2 = r * r;
    int y0 = RG_MAX(0, cy - r);
    int y1 = RG_MIN(CH - 1, cy + r);
    for (int y = y0; y <= y1; ++y)
    {
        int dy = y - cy;
        int dx = (int)sqrtf((float)(r2 - dy * dy));
        int x0 = RG_MAX(0, cx - dx);
        int x1 = RG_MIN(CW - 1, cx + dx);
        uint16_t *row = fb + y * CW;
        for (int x = x0; x <= x1; ++x)
            row[x] = col_be;
    }
}

static void fill_circle_alpha(uint16_t *fb, int cx, int cy, int r, uint16_t col_be, int alpha256)
{
    if (alpha256 <= 0)
        return;
    if (alpha256 >= 255)
    {
        fill_circle(fb, cx, cy, r, col_be);
        return;
    }
    if (r <= 0)
    {
        put_px_alpha(fb, cx, cy, col_be, alpha256);
        return;
    }
    int r2 = r * r;
    int y0 = RG_MAX(0, cy - r);
    int y1 = RG_MIN(CH - 1, cy + r);
    for (int y = y0; y <= y1; ++y)
    {
        int dy = y - cy;
        int dx = (int)sqrtf((float)(r2 - dy * dy));
        int x0 = RG_MAX(0, cx - dx);
        int x1 = RG_MIN(CW - 1, cx + dx);
        uint16_t *row = fb + y * CW;
        for (int x = x0; x <= x1; ++x)
            row[x] = blend565be(row[x], col_be, alpha256);
    }
}

typedef struct
{
    uint8_t ch; // ASCII or 0xE9 ('é')
    uint8_t rows[7];
} glyph5x7_t;

static const glyph5x7_t font5x7[] = {
    {' ',  {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}},
    {'!',  {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04}},
    {'&',  {0x0C, 0x12, 0x14, 0x08, 0x15, 0x12, 0x0D}},
    {'+',  {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00}},
    {'-',  {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}},
    {'.',  {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C}},
    {'/',  {0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10}},
    {'0',  {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}},
    {'1',  {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}},
    {'2',  {0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F}},
    {'3',  {0x1E, 0x01, 0x01, 0x0E, 0x01, 0x01, 0x1E}},
    {'4',  {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}},
    {'5',  {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}},
    {'6',  {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}},
    {'7',  {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}},
    {'8',  {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}},
    {'9',  {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}},
    {':',  {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00}},
    {'<',  {0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02}},
    {'>',  {0x10, 0x08, 0x04, 0x02, 0x04, 0x08, 0x10}},
    {'A',  {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}},
    {'B',  {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}},
    {'C',  {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}},
    {'D',  {0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E}},
    {'E',  {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}},
    {'F',  {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10}},
    {'G',  {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0E}},
    {'H',  {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}},
    {'I',  {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}},
    {'J',  {0x07, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0C}},
    {'K',  {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}},
    {'L',  {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}},
    {'M',  {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}},
    {'N',  {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11}},
    {'O',  {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}},
    {'P',  {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}},
    {'Q',  {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}},
    {'R',  {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}},
    {'S',  {0x0E, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}},
    {'T',  {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}},
    {'U',  {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}},
    {'V',  {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}},
    {'W',  {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11}},
    {'X',  {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11}},
    {'Y',  {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04}},
    {'Z',  {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F}},
    {'_',  {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F}},
    {'a',  {0x00, 0x00, 0x0E, 0x01, 0x0F, 0x11, 0x0F}},
    {0xE4, {0x0A, 0x00, 0x0E, 0x01, 0x0F, 0x11, 0x0F}}, // 'ä'
    {'b',  {0x10, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x1E}},
    {'c',  {0x00, 0x00, 0x0E, 0x10, 0x10, 0x10, 0x0E}},
    {'d',  {0x01, 0x01, 0x0F, 0x11, 0x11, 0x11, 0x0F}},
    {'e',  {0x00, 0x00, 0x0E, 0x11, 0x1F, 0x10, 0x0E}},
    {0xE9, {0x02, 0x04, 0x0E, 0x11, 0x1F, 0x10, 0x0E}}, // 'é'
    {'f',  {0x06, 0x09, 0x08, 0x1C, 0x08, 0x08, 0x08}},
    {'g',  {0x00, 0x00, 0x0F, 0x11, 0x0F, 0x01, 0x0E}},
    {'h',  {0x10, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x11}},
    {'i',  {0x04, 0x00, 0x0C, 0x04, 0x04, 0x04, 0x0E}},
    {'j',  {0x02, 0x00, 0x06, 0x02, 0x02, 0x12, 0x0C}},
    {'k',  {0x10, 0x10, 0x12, 0x14, 0x18, 0x14, 0x12}},
    {'l',  {0x0C, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}},
    {'m',  {0x00, 0x00, 0x1A, 0x15, 0x15, 0x15, 0x15}},
    {'n',  {0x00, 0x00, 0x1E, 0x11, 0x11, 0x11, 0x11}},
    {'o',  {0x00, 0x00, 0x0E, 0x11, 0x11, 0x11, 0x0E}},
    {0xF6, {0x0A, 0x00, 0x0E, 0x11, 0x11, 0x11, 0x0E}}, // 'ö'
    {'p',  {0x00, 0x00, 0x1E, 0x11, 0x1E, 0x10, 0x10}},
    {'q',  {0x00, 0x00, 0x0F, 0x11, 0x0F, 0x01, 0x01}},
    {'r',  {0x00, 0x00, 0x16, 0x19, 0x10, 0x10, 0x10}},
    {'s',  {0x00, 0x00, 0x0F, 0x10, 0x0E, 0x01, 0x1E}},
    {'t',  {0x08, 0x08, 0x1C, 0x08, 0x08, 0x09, 0x06}},
    {'u',  {0x00, 0x00, 0x11, 0x11, 0x11, 0x13, 0x0D}},
    {0xFC, {0x0A, 0x00, 0x11, 0x11, 0x11, 0x13, 0x0D}}, // 'ü'
    {'v',  {0x00, 0x00, 0x11, 0x11, 0x11, 0x0A, 0x04}},
    {'w',  {0x00, 0x00, 0x11, 0x11, 0x15, 0x15, 0x0A}},
    {'x',  {0x00, 0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11}},
    {'y',  {0x00, 0x00, 0x11, 0x11, 0x0F, 0x01, 0x0E}},
    {'z',  {0x00, 0x00, 0x1F, 0x02, 0x04, 0x08, 0x1F}},
};

static const uint8_t *find_glyph(uint8_t c)
{
    for (size_t i = 0; i < RG_COUNT(font5x7); ++i)
    {
        if (font5x7[i].ch == c)
            return font5x7[i].rows;
    }
    return font5x7[0].rows;
}

static void draw_text_1x_outlined_pos_alpha(uint16_t *fb, int x, int y, const char *str,
                                            uint16_t fg_be, uint16_t outline_be, int alpha256, bool centered)
{
    if (alpha256 <= 0 || !str)
        return;

    // Decode UTF-8 Latin-1 (e.g. 'é' = C3 A9, 'ä' = C3 A4, 'ö' = C3 B6, 'ü' = C3 BC) into single glyph codes
    uint8_t glyphs[64];
    int len = 0;
    for (const uint8_t *p = (const uint8_t *)str; *p && len < (int)sizeof(glyphs); )
    {
        if (p[0] == 0xC3 && (p[1] & 0xC0) == 0x80)
        {
            glyphs[len++] = (uint8_t)(0xC0 | (p[1] & 0x3F));
            p += 2;
        }
        else if (p[0] == 0xC2 && (p[1] & 0xC0) == 0x80)
        {
            glyphs[len++] = p[1];
            p += 2;
        }
        else
        {
            glyphs[len++] = *p++;
        }
    }
    if (len <= 0)
        return;

    int x0 = centered ? (CW - (len * 6 - 1)) / 2 : x;

    // Pass 1: crisp 1px borderless dark outline + subtle bottom-right drop shadow
    for (int i = 0; i < len; ++i)
    {
        const uint8_t *rows = find_glyph(glyphs[i]);
        int gx = x0 + i * 6;
        for (int r = 0; r < 7; ++r)
        {
            for (int c = 0; c < 5; ++c)
            {
                if (!(rows[r] & (1 << (4 - c))))
                    continue;
                int px = gx + c;
                int py = y + r;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        if (dx != 0 || dy != 0)
                            put_px_alpha(fb, px + dx, py + dy, outline_be, alpha256);
                put_px_alpha(fb, px + 1, py + 2, outline_be, alpha256);
            }
        }
    }

    // Pass 2: vibrant foreground glyphs
    for (int i = 0; i < len; ++i)
    {
        const uint8_t *rows = find_glyph(glyphs[i]);
        int gx = x0 + i * 6;
        for (int r = 0; r < 7; ++r)
            for (int c = 0; c < 5; ++c)
                if (rows[r] & (1 << (4 - c)))
                    put_px_alpha(fb, gx + c, y + r, fg_be, alpha256);
    }
}

static void draw_text_1x_outlined_alpha(uint16_t *fb, int y, const char *str, uint16_t fg_be, uint16_t outline_be, int alpha256)
{
    draw_text_1x_outlined_pos_alpha(fb, 0, y, str, fg_be, outline_be, alpha256, true);
}

static void draw_text_1x_outlined(uint16_t *fb, int y, const char *str, uint16_t fg_be, uint16_t outline_be)
{
    draw_text_1x_outlined_pos_alpha(fb, 0, y, str, fg_be, outline_be, 256, true);
}

static void draw_text_2x_outlined(uint16_t *fb, int y, const char *str, uint16_t fg_top, uint16_t fg_bot, uint16_t outline_be)
{
    int len = (int)strlen(str);
    int char_step = 12; // 5*2 + 2px spacing
    int total_w = len * char_step - 2;
    int x0 = (CW - total_w) / 2;

    // Pass 1: crisp thick outline + drop shadow
    for (int i = 0; i < len; ++i)
    {
        const uint8_t *rows = find_glyph((uint8_t)str[i]);
        int gx = x0 + i * char_step;
        for (int r = 0; r < 7; ++r)
        {
            for (int c = 0; c < 5; ++c)
            {
                if (rows[r] & (1 << (4 - c)))
                {
                    fill_rect(fb, gx + c * 2 - 1, y + r * 2 - 1, 4, 4, outline_be);
                    fill_rect(fb, gx + c * 2 + 1, y + r * 2 + 2, 2, 2, outline_be);
                }
            }
        }
    }

    // Pass 2: vibrant 2-tone vertical arcade fill
    for (int i = 0; i < len; ++i)
    {
        const uint8_t *rows = find_glyph((uint8_t)str[i]);
        int gx = x0 + i * char_step;
        for (int r = 0; r < 7; ++r)
        {
            uint16_t col = (r < 4) ? fg_top : fg_bot;
            for (int c = 0; c < 5; ++c)
            {
                if (rows[r] & (1 << (4 - c)))
                    fill_rect(fb, gx + c * 2, y + r * 2, 2, 2, col);
            }
        }
    }
}

// =========================================================================
// Procedural scene state (heap-allocated to keep main task stack roomy)
// =========================================================================

#define NUM_STARS 48
#define NUM_SMOKE 52
#define NUM_FW_SPARKS 76

typedef struct
{
    float x, y;
    uint8_t layer;
    uint8_t phase;
} star_t;

typedef struct
{
    bool active;
    float x, y, vx, vy;
    float r;
    int age, max_age;
    uint8_t kind;
} smoke_t;

typedef struct
{
    bool active;
    float x, y, vx, vy;
    int age, max_age;
    uint16_t color_be;
} spark_t;

static uint32_t rng_state = 0xA5720601u;
static uint32_t rng_next(void)
{
    rng_state = rng_state * 1664525u + 1013904223u;
    return rng_state;
}
static float rng_f(float a, float b)
{
    return a + (b - a) * ((float)(rng_next() & 0xFFFF) / 65535.0f);
}

static void spawn_smoke(smoke_t *pool, float x, float y, float vx, float vy, float r, int max_age, uint8_t kind)
{
    for (int i = 0; i < NUM_SMOKE; ++i)
    {
        if (!pool[i].active)
        {
            pool[i] = (smoke_t){.active = true, .x = x, .y = y, .vx = vx, .vy = vy, .r = r, .age = 0, .max_age = max_age, .kind = kind};
            return;
        }
    }
}

static void draw_mars_bg(uint16_t *fb, const star_t *stars, int t_ms, float scroll_dx, float scroll_dy, int mars_mix256)
{
    uint16_t star_dim = col565be(96, 118, 168);
    uint16_t star_mid = col565be(184, 212, 248);
    uint16_t star_hi = col565be(252, 248, 244);
    uint16_t star_cy = col565be(96, 232, 255);

    if (mars_mix256 < 0)
        mars_mix256 = 0;
    else if (mars_mix256 > 256)
        mars_mix256 = 256;

    for (int y = 0; y < CH; ++y)
    {
        // Space deep navy-indigo gradient
        int sr = 8 + (y * 8) / CH;
        int sg = 12 + (y * 10) / CH;
        int sb = 28 + (y * 20) / CH;
        // Martian dusky crimson-rust twilight gradient at horizon
        int mr = 10 + (y * 74) / CH;
        int mg = 10 + (y * 26) / CH;
        int mb = 28 + (y * 10) / CH;
        uint8_t r = (uint8_t)((sr * (256 - mars_mix256) + mr * mars_mix256) >> 8);
        uint8_t g = (uint8_t)((sg * (256 - mars_mix256) + mg * mars_mix256) >> 8);
        uint8_t b = (uint8_t)((sb * (256 - mars_mix256) + mb * mars_mix256) >> 8);
        uint16_t row_col = col565be(r, g, b);
        uint16_t *row = fb + y * CW;
        for (int x = 0; x < CW; ++x)
            row[x] = row_col;
    }

    int frame = t_ms / 110;
    for (int i = 0; i < NUM_STARS; ++i)
    {
        float spd = (stars[i].layer == 0) ? 0.25f : (stars[i].layer == 1 ? 0.6f : 1.1f);
        int sx = ((int)(stars[i].x - scroll_dx * spd) % CW + CW) % CW;
        int sy = ((int)(stars[i].y + scroll_dy * spd) % CH + CH) % CH;
        // Dim lower-horizon stars subtly while Mars twilight is active
        if (mars_mix256 > 128 && sy > 76)
            continue;
        bool twinkle = ((frame + stars[i].phase) % 9) == 0;
        if (stars[i].layer == 0)
            put_px(fb, sx, sy, twinkle ? star_mid : star_dim);
        else if (stars[i].layer == 1)
            put_px(fb, sx, sy, twinkle ? star_hi : star_mid);
        else
        {
            uint16_t c = twinkle ? star_cy : star_hi;
            put_px(fb, sx, sy, c);
            if (twinkle)
            {
                put_px(fb, sx - 1, sy, star_mid);
                put_px(fb, sx + 1, sy, star_mid);
                put_px(fb, sx, sy - 1, star_mid);
                put_px(fb, sx, sy + 1, star_mid);
            }
        }
    }
}

static void draw_space_bg(uint16_t *fb, const star_t *stars, int t_ms, float scroll_dx, float scroll_dy, bool draw_gradient)
{
    if (draw_gradient)
    {
        draw_mars_bg(fb, stars, t_ms, scroll_dx, scroll_dy, 0);
        return;
    }
    uint16_t sky_flat = col565be(8, 12, 28);
    uint16_t star_dim = col565be(96, 118, 168);
    uint16_t star_mid = col565be(184, 212, 248);
    uint16_t star_hi = col565be(252, 248, 244);
    for (int i = 0; i < CW * CH; ++i)
        fb[i] = sky_flat;
    int frame = t_ms / 110;
    for (int i = 0; i < NUM_STARS; ++i)
    {
        int sx = (int)stars[i].x % CW;
        int sy = (int)stars[i].y % CH;
        bool twinkle = ((frame + stars[i].phase) % 9) == 0;
        put_px(fb, sx, sy, twinkle ? star_hi : (stars[i].layer == 0 ? star_dim : star_mid));
    }
}

static void draw_smoke_puff(uint16_t *fb, int cx, int cy, int r, float life, uint8_t kind)
{
    if (kind == 1)
    {
        uint16_t c_out = (life < 0.5f) ? col565be(224, 68, 40) : col565be(144, 156, 176);
        uint16_t c_in = (life < 0.45f) ? col565be(252, 184, 56) : col565be(220, 228, 240);
        fill_circle(fb, cx, cy, r, c_out);
        if (r >= 2)
            fill_circle(fb, cx, cy - 1, r - 1, c_in);
    }
    else if (kind == 2)
    {
        uint16_t c_sh = (life < 0.5f) ? col565be(76, 48, 44) : col565be(44, 48, 60);
        uint16_t c_mid = (life < 0.4f) ? col565be(148, 84, 56) : col565be(96, 102, 118);
        uint16_t c_hi = (life < 0.35f) ? col565be(244, 156, 56) : col565be(140, 146, 164);
        fill_circle(fb, cx, cy + 1, r, c_sh);
        fill_circle(fb, cx, cy, r, c_mid);
        if (r >= 2)
            fill_circle(fb, cx, cy - 1, r - 1, c_hi);
    }
    else
    {
        uint16_t c_sh = (life < 0.65f) ? col565be(110, 126, 156) : col565be(76, 90, 118);
        uint16_t c_mid = (life < 0.55f) ? col565be(196, 208, 226) : col565be(136, 152, 176);
        uint16_t c_hi = (life < 0.40f) ? col565be(240, 246, 252) : col565be(196, 208, 226);
        fill_circle(fb, cx, cy + 1, r, c_sh);
        fill_circle(fb, cx, cy, r, c_mid);
        if (r >= 2)
            fill_circle(fb, cx, cy - 1, r - 1, c_hi);
    }
}

static void draw_spinner_12_alpha(uint16_t *fb, int cx, int cy, int r, int step, int alpha256)
{
    if (alpha256 <= 0)
        return;
    static const uint8_t trail_rgb[6][3] = {
        {120, 248, 255}, // bright cyan head
        {72,  212, 255},
        {48,  156, 232},
        {32,  104, 180},
        {22,  64,  120},
        {14,  38,  72},
    };
    for (int i = 0; i < 12; ++i)
    {
        float ang = ((float)i / 12.0f) * 2.0f * M_PI - (float)M_PI * 0.5f;
        int px = cx + (int)roundf(cosf(ang) * (float)r);
        int py = cy + (int)roundf(sinf(ang) * (float)r);
        int dist = (step - i + 12) % 12;
        int ti = (dist < 6) ? dist : 5;
        uint16_t c = col565be(trail_rgb[ti][0], trail_rgb[ti][1], trail_rgb[ti][2]);
        fill_circle_alpha(fb, px, py, (dist < 2) ? 2 : 1, c, alpha256);
    }
}

static void draw_mars_boulder(uint16_t *fb, int x, int y, int sz)
{
    uint16_t c_hi = col565be(212, 92, 52);
    uint16_t c_md = col565be(148, 52, 34);
    uint16_t c_sh = col565be(68, 22, 20);
    if (sz == 2)
    {
        // Large sculpted pixel boulder with cast shadow
        fill_rect(fb, x + 2, y + 3, 6, 1, c_sh);
        fill_rect(fb, x + 1, y, 4, 1, c_hi);
        fill_rect(fb, x, y + 1, 6, 2, c_md);
        fill_rect(fb, x, y + 1, 2, 1, c_hi);
        fill_rect(fb, x + 4, y + 2, 2, 1, c_sh);
        put_px(fb, x + 5, y + 1, c_sh);
    }
    else
    {
        // Medium rock
        fill_rect(fb, x + 1, y + 2, 4, 1, c_sh);
        fill_rect(fb, x, y + 1, 4, 1, c_md);
        fill_rect(fb, x, y, 2, 1, c_hi);
        put_px(fb, x + 3, y + 1, c_sh);
    }
}

static void draw_mars_crater(uint16_t *fb, int cx, int cy, int rx, int ry)
{
    uint16_t c_lip = col565be(208, 86, 48);
    uint16_t c_rim = col565be(168, 60, 34);
    uint16_t c_pit = col565be(68, 22, 18);
    for (int dy = -ry; dy <= ry; ++dy)
    {
        for (int dx = -rx; dx <= rx; ++dx)
        {
            float e = ((float)(dx * dx) / (float)(rx * rx)) +
                      ((float)(dy * dy) / (float)(ry * ry));
            if (e <= 1.0f)
                put_px(fb, cx + dx, cy + dy, (dy < 0) ? c_pit : c_rim);
            else if (e <= 1.32f && dy >= 0 && abs(dx) < rx)
                put_px(fb, cx + dx, cy + dy, c_lip);
        }
    }
}

static void draw_mars_terrain(uint16_t *fb, const rt_grid_t *launchpad, int y_off, bool go_green, bool blink_on)
{
    uint16_t ridge_dark = col565be(66, 24, 32);
    uint16_t ridge_mid  = col565be(94, 36, 40);
    uint16_t ridge_lit  = col565be(164, 68, 52);
    uint16_t soil_rim   = col565be(220, 108, 60);
    uint16_t soil_hi    = col565be(184, 68, 36);
    uint16_t soil_mid   = col565be(138, 46, 30);
    uint16_t soil_dark  = col565be(76, 24, 22);
    uint16_t wind_lit   = col565be(204, 88, 48);
    uint16_t pebble     = col565be(104, 34, 24);
    uint16_t beacon_col = go_green ? col565be(48, 240, 128)
                                   : (blink_on ? col565be(252, 180, 48) : col565be(112, 68, 24));

    int base_gy = 85 + y_off;
    if (base_gy >= CH + 8)
        return;

    // 1. Far jagged Martian mountain & mesa ridge silhouette with cliff facets
    for (int x = 0; x < CW; ++x)
    {
        int mh;
        if (x < 16)
            mh = 67 + ((x % 3 == 0) ? 1 : 0);
        else if (x < 28)
            mh = 67 + (x - 16);
        else if (x < 44)
            mh = 79 - ((x % 5 == 0) ? 1 : 0);
        else if (x < 114)
            mh = 83 - (((x / 9) & 1) ? 1 : 0);
        else if (x < 128)
            mh = 81 - (x - 114) / 2;
        else if (x < 142)
            mh = 73 + ((x % 4 == 0) ? 1 : 0);
        else
            mh = 65 + (x - 142) / 3;

        int top = mh + y_off;
        int bot = RG_MIN(CH, base_gy + 2);
        if (top < bot)
        {
            uint16_t col = ((x >= 18 && x < 28) || (x >= 142)) ? ridge_dark : ridge_mid;
            fill_rect(fb, x, top, 1, bot - top, col);
            if (top >= 0 && top < CH)
                put_px(fb, x, top, ridge_lit);
        }
    }

    // 2. Undulating Martian horizon & Bayer-dithered regolith layers
    for (int x = 0; x < CW; ++x)
    {
        int hill = 0;
        if (x < 36)
        {
            float t = (float)(36 - x) / 36.0f;
            hill = -(int)(t * t * 5.0f);
        }
        else if (x > 128)
        {
            float t = (float)(x - 128) / 32.0f;
            hill = -(int)(t * t * 4.0f);
        }
        int gy = base_gy + hill;
        for (int y = RG_MAX(0, gy); y < CH; ++y)
        {
            int dy = y - gy;
            uint16_t c;
            if (dy == 0)
                c = soil_rim;
            else if (dy < 4)
                c = soil_hi;
            else if (dy == 4)
                c = ((x + y) & 1) ? soil_mid : soil_hi;
            else if (dy < 10)
                c = soil_mid;
            else if (dy == 10)
                c = ((x + y) & 1) ? soil_dark : soil_mid;
            else
                c = soil_dark;
            put_px(fb, x, y, c);
        }
    }

    // 3. Wind-swept dusty surface streaks & subtle pebble details
    fill_rect(fb, 4, base_gy + 3, 18, 1, wind_lit);
    fill_rect(fb, 14, base_gy + 6, 12, 1, wind_lit);
    fill_rect(fb, 126, base_gy + 4, 22, 1, wind_lit);
    fill_rect(fb, 138, base_gy + 7, 14, 1, wind_lit);

    // Subtle Martian footprint dots leading from pad toward the Martian
    put_px(fb, 114, base_gy + 1, pebble);
    put_px(fb, 117, base_gy + 2, pebble);
    put_px(fb, 120, base_gy + 1, pebble);
    // Tiny scattered surface pebbles
    put_px(fb, 8, base_gy + 15, pebble);
    put_px(fb, 34, base_gy + 12, pebble);
    put_px(fb, 38, base_gy + 28, pebble);
    put_px(fb, 122, base_gy + 16, pebble);
    put_px(fb, 152, base_gy + 18, pebble);

    // 4. Layered rimmed Martian craters (kept clear of center "Appuyez sur A" band)
    draw_mars_crater(fb, 22, base_gy + 11, 11, 3);
    draw_mars_crater(fb, 138, base_gy + 10, 12, 3);
    draw_mars_crater(fb, 14, base_gy + 27, 8, 2);
    draw_mars_crater(fb, 146, base_gy + 26, 9, 2);

    // 5. Sculpted multi-tone Martian boulders & rock clusters
    draw_mars_boulder(fb, 28, base_gy - 3, 2);
    draw_mars_boulder(fb, 10, base_gy - 2, 1);
    draw_mars_boulder(fb, 143, base_gy - 3, 2);
    draw_mars_boulder(fb, 34, base_gy + 4, 1);
    draw_mars_boulder(fb, 128, base_gy + 2, 1);

    // 6. Dedicated hand-pixelled launchpad sprite + blinking tower beacons
    int lx = (CW - launchpad->frame_w) / 2; // 42
    int ly = 87 + y_off - launchpad->frame_h; // 57 + y_off
    blit_grid_frame(fb, launchpad, 0, lx, ly);
    fill_rect(fb, lx + 8, ly - 1, 2, 2, beacon_col);
    fill_rect(fb, lx + 66, ly + 5, 2, 2, beacon_col);
}

static void draw_diagonal_flame(uint16_t *fb, int tx, int ty, int frame)
{
    uint16_t c_w = col565be(248, 252, 248);
    uint16_t c_y = col565be(248, 232, 72);
    uint16_t c_o = col565be(248, 136, 24);
    uint16_t c_r = col565be(216, 56, 24);

    static const int lens[4] = {13, 15, 11, 14};
    int len = lens[frame & 3];
    for (int i = 0; i < len; ++i)
    {
        int px = tx - (int)(i * 0.65f);
        int py = ty + (int)(i * 0.76f);
        int rad = (i < 4) ? 3 : (i < 8 ? 2 : 1);
        uint16_t col = (i < 3) ? c_w : (i < 6 ? c_y : (i < 10 ? c_o : c_r));
        fill_circle(fb, px, py, rad, col);
        if (i < 5)
            fill_circle(fb, px, py, RG_MAX(0, rad - 1), (i < 2) ? c_w : c_y);
    }
}

static void draw_moon_crater(uint16_t *fb, int cx, int cy)
{
    // Scorched dark impact crater & rim on the Moon after rocket hit
    fill_circle(fb, cx, cy, 11, col565be(64, 56, 68));
    fill_circle(fb, cx, cy, 8, col565be(28, 24, 34));
    fill_circle(fb, cx - 1, cy - 1, 5, col565be(14, 12, 20));
    put_px(fb, cx - 7, cy - 5, col565be(176, 112, 64));
    put_px(fb, cx + 6, cy + 4, col565be(152, 92, 52));
    put_px(fb, cx - 3, cy + 7, col565be(116, 72, 48));
}

static void draw_explosion_fireball(uint16_t *fb, int cx, int cy, int exp_ms)
{
    if (exp_ms < 0 || exp_ms >= 980)
        return;

    // Expanding multi-layer 8-bit fireball (white -> yellow -> orange -> red)
    float u = (float)exp_ms / 980.0f;
    float grow = (u < 0.30f) ? (u / 0.30f) : (1.0f - (u - 0.30f) / 0.70f);
    if (grow < 0.0f)
        grow = 0.0f;

    int r_red = (int)(8 + grow * 22.0f);
    int r_ora = (int)(6 + grow * 17.0f);
    int r_yel = (int)(4 + grow * 12.0f);
    int r_wht = (int)(grow * 7.0f);

    if (exp_ms < 880)
        fill_circle(fb, cx, cy, r_red, col565be(208, 44, 24));
    if (exp_ms < 720)
        fill_circle(fb, cx - 2, cy - 1, r_ora, col565be(248, 124, 28));
    if (exp_ms < 540)
        fill_circle(fb, cx + 1, cy - 2, r_yel, col565be(252, 224, 68));
    if (exp_ms < 300 && r_wht > 0)
        fill_circle(fb, cx, cy, r_wht, col565be(255, 252, 240));

    // Secondary puffy lobes for classic arcade explosion silhouette
    if (exp_ms < 760)
    {
        int lobe_d = (int)(5 + grow * 12.0f);
        int lobe_r = (int)(3 + grow * 6.0f);
        fill_circle(fb, cx - lobe_d, cy + 3, lobe_r, col565be(248, 124, 28));
        fill_circle(fb, cx + lobe_d - 2, cy - 4, lobe_r, col565be(248, 160, 40));
        fill_circle(fb, cx + 3, cy + lobe_d - 3, RG_MAX(2, lobe_r - 1), col565be(208, 44, 24));
    }
}

static void spawn_explosion_debris(spark_t *sparks, smoke_t *smoke, float cx, float cy)
{
    const uint16_t cols[5] = {
        col565be(255, 252, 240),
        col565be(252, 224, 68),
        col565be(248, 128, 32),
        col565be(216, 52, 28),
        col565be(164, 172, 188),
    };
    int spawned = 0;
    for (int i = 0; i < NUM_FW_SPARKS && spawned < 32; ++i)
    {
        if (!sparks[i].active)
        {
            float ang = ((float)spawned / 32.0f) * 2.0f * M_PI + rng_f(-0.18f, 0.18f);
            float spd = rng_f(0.95f, 3.10f);
            sparks[i] = (spark_t){
                .active = true,
                .x = cx, .y = cy,
                .vx = cosf(ang) * spd, .vy = sinf(ang) * spd,
                .age = 0, .max_age = 22 + (int)(rng_next() % 18),
                .color_be = cols[spawned % 5],
            };
            spawned++;
        }
    }
    for (int i = 0; i < 12; ++i)
    {
        float ang = rng_f(0.0f, 2.0f * M_PI);
        float spd = rng_f(0.25f, 1.05f);
        spawn_smoke(smoke,
                    cx + rng_f(-6.0f, 6.0f), cy + rng_f(-6.0f, 6.0f),
                    cosf(ang) * spd, sinf(ang) * spd - 0.15f,
                    rng_f(3.0f, 5.5f), 28 + (int)(rng_next() % 18), 2);
    }
}

static void draw_logo_finale(uint16_t *canvas, spark_t *sparks, const rt_grid_t *logo, int a_ms, int frames_drawn)
{
    const uint16_t c_white = col565be(248, 252, 248);

    // Let lingering Moon explosion debris fade out naturally (no fireworks)
    for (int i = 0; i < NUM_FW_SPARKS; ++i)
    {
        if (!sparks[i].active)
            continue;
        int sx = (int)sparks[i].x;
        int sy = (int)sparks[i].y;
        uint16_t sc = (sparks[i].age > sparks[i].max_age - 6 && (frames_drawn & 1)) ? c_white : sparks[i].color_be;
        put_px(canvas, sx, sy, sc);
        if (sparks[i].age < 8)
        {
            put_px(canvas, sx + 1, sy, sc);
            put_px(canvas, sx, sy + 1, sc);
        }
    }

    if (a_ms >= 5700)
    {
        int lx = (CW - logo->frame_w) / 2;
        int ly = 42;
        if (a_ms < 5960)
        {
            float lu = fminf(1.0f, (float)(a_ms - 5700) / 260.0f);
            int bounce = (int)((1.0f - lu) * 14.0f) - (int)(sinf(lu * M_PI) * 4.0f);
            ly = 42 + bounce;
        }
        else if (a_ms >= LOGO_HOLD_END_MS)
        {
            float gu = fminf(1.0f, (float)(a_ms - LOGO_HOLD_END_MS) / (float)(LOGO_GLIDE_END_MS - LOGO_HOLD_END_MS));
            // Smooth cubic ease-in-out upward glide y=42 -> y=12
            float ease = (gu < 0.5f) ? (4.0f * gu * gu * gu) : (1.0f - powf(-2.0f * gu + 2.0f, 3.0f) * 0.5f);
            ly = 42 - (int)roundf(ease * 30.0f);
        }
        blit_grid_frame(canvas, logo, 0, lx, ly);
    }
}

static void upscale_and_push(const uint16_t *canvas, uint16_t *fb320, int fade256)
{
    for (int y = 0; y < CH; ++y)
    {
        const uint16_t *src = canvas + y * CW;
        uint16_t *dst0 = fb320 + (y * 2) * FBW;
        uint16_t *dst1 = dst0 + FBW;
        if (fade256 >= 255)
        {
            for (int x = 0; x < CW; ++x)
            {
                uint16_t p = src[x];
                dst0[x * 2] = p;
                dst0[x * 2 + 1] = p;
                dst1[x * 2] = p;
                dst1[x * 2 + 1] = p;
            }
        }
        else
        {
            for (int x = 0; x < CW; ++x)
            {
                uint16_t p = dim565be(src[x], fade256);
                dst0[x * 2] = p;
                dst0[x * 2 + 1] = p;
                dst1[x * 2] = p;
                dst1[x * 2 + 1] = p;
            }
        }
    }
    rg_display_write_rect(0, 0, FBW, FBH, FBW * 2, fb320, RG_DISPLAY_WRITE_NOSWAP);
}

// =========================================================================
// Public API
// =========================================================================

boot_anim_mode_t boot_anim_get_mode(void)
{
    int mode = (int)rg_settings_get_number(NS_GLOBAL, SETTING_BOOT_ANIM, BOOT_ANIM_COLD);
    if (mode < 0 || mode >= BOOT_ANIM_MODE_COUNT)
        mode = BOOT_ANIM_COLD;
    return (boot_anim_mode_t)mode;
}

void boot_anim_set_mode(boot_anim_mode_t mode)
{
    if (mode >= BOOT_ANIM_MODE_COUNT)
        mode = BOOT_ANIM_COLD;
    rg_settings_set_number(NS_GLOBAL, SETTING_BOOT_ANIM, (int)mode);
}

void boot_anim_play(void)
{
    uint16_t *canvas = rg_alloc(CW * CH * sizeof(uint16_t), MEM_FAST);
    uint16_t *fb320 = rg_alloc(FBW * FBH * sizeof(uint16_t), MEM_SLOW);
    star_t *stars = rg_alloc(NUM_STARS * sizeof(star_t), MEM_SLOW);
    smoke_t *smoke = rg_alloc(NUM_SMOKE * sizeof(smoke_t), MEM_SLOW);
    spark_t *sparks = rg_alloc(NUM_FW_SPARKS * sizeof(spark_t), MEM_SLOW);
    if (!canvas || !fb320 || !stars || !smoke || !sparks)
    {
        RG_LOGE("Boot animation OOM\n");
        free(canvas);
        free(fb320);
        free(stars);
        free(smoke);
        free(sparks);
        return;
    }

    rt_grid_t g_rocket = {0}, g_flame = {0}, g_martian = {0}, g_pad = {0};
    rt_grid_t g_moon = {0}, g_saturn = {0}, g_logo = {0};

    load_grid_override_or_static(&g_rocket,  "rocket_grid.png",  &boot_grid_rocket_grid);
    load_grid_override_or_static(&g_flame,   "flame_grid.png",   &boot_grid_flame_grid);
    load_grid_override_or_static(&g_martian, "martian_grid.png", &boot_grid_martian_grid);
    load_grid_override_or_static(&g_pad,     "launchpad.png",    &boot_grid_launchpad);
    load_grid_override_or_static(&g_moon,    "moon.png",         &boot_grid_moon);
    load_grid_override_or_static(&g_saturn,  "saturn.png",       &boot_grid_saturn);
    load_grid_override_or_static(&g_logo,    "logo.png",         &boot_grid_logo);

    bool using_sd_wav = false;
    sd_wav_buf = NULL;
    sd_wav_len = 0;
    if (rg_storage_ready())
    {
        void *wdata = NULL;
        size_t wlen = 0;
        const char *wav_path = BOOT_OVERRIDE_DIR "/boot.wav";
        if (rg_storage_read_file(wav_path, &wdata, &wlen, 0) && wdata && wlen > 44)
        {
            sd_wav_buf = (uint8_t *)wdata;
            sd_wav_len = wlen;
            using_sd_wav = true;
            RG_LOGI("Loaded SD boot audio '%s' (%u bytes)\n", wav_path, (unsigned)wlen);
        }
        else if (wdata)
        {
            free(wdata);
        }
    }

    rng_state = 0xA5720601u;
    for (int i = 0; i < NUM_STARS; ++i)
    {
        stars[i].x = rng_f(0, CW);
        stars[i].y = rng_f(0, CH);
        stars[i].layer = (uint8_t)(i % 3);
        stars[i].phase = (uint8_t)(rng_next() % 12);
    }
    memset(smoke, 0, NUM_SMOKE * sizeof(smoke_t));
    memset(sparks, 0, NUM_FW_SPARKS * sizeof(spark_t));

    int target_bl = (int)rg_display_get_backlight();
    bool prev_mute = rg_audio_get_mute();
    bool replay_fade_pending = !rg_system_get_app()->isColdBoot;

    rg_display_sync(true);
    if (replay_fade_pending)
        rg_display_fade_backlight(0, 0);

    bool audio_started = false;
    audio_stop = false;
    audio_finished = true;

    const uint16_t c_white = col565be(255, 248, 244);
    const uint16_t c_black = col565be(0, 0, 0);
    const uint16_t c_gold  = col565be(248, 224, 72);
    const uint16_t c_oran  = col565be(248, 128, 32);
    const uint16_t c_cyan  = col565be(88, 236, 248);
    const uint16_t c_blue  = col565be(48, 152, 236);
    const uint16_t c_pblue = col565be(64, 128, 224);
    const uint16_t c_pred  = col565be(208, 112, 72);
    const uint16_t c_earth  = col565be(96, 184, 255);
    const uint16_t c_silver = col565be(164, 184, 214);
    const uint16_t c_flash  = col565be(255, 244, 212);

    char ver_str[32];
    const char *raw_ver = rg_system_get_app()->version;
    snprintf(ver_str, sizeof(ver_str), "v%s", (raw_ver && raw_ver[0]) ? raw_ver : "1.0");

    // =====================================================================
    // Stage A — Interactive Mars Launchpad + cute Martian ("Appuyez sur A")
    // =====================================================================
    RG_LOGI("Boot animation waiting for A... (audio=%s)\n",
            using_sd_wav ? "SD boot.wav" : "built-in ADPCM");

    bool wait_a_release = (rg_input_read_gamepad() & RG_KEY_A) != 0;
    bool skipped = false;
    int64_t t_idle_start = rg_system_timer();
    int64_t t_launch = 0;
    int frames_drawn = 0;

    while (true)
    {
        int idle_ms = (int)((rg_system_timer() - t_idle_start) / 1000);
        ble_companion_process_ui_requests();
        if (ble_companion_has_pending_action())
        {
            RG_LOGI("Boot animation interrupted by BLE action at %d ms\n", idle_ms);
            skipped = true;
            break;
        }
        uint32_t keys = rg_input_read_gamepad();
        uint32_t ble_key = ble_companion_consume_keys();
        if (ble_key & (RG_KEY_VOL_UP | RG_KEY_VOL_DOWN))
        {
            int vol = rg_audio_get_volume() + ((ble_key & RG_KEY_VOL_UP) ? 5 : -5);
            if (vol < 0) vol = 0;
            if (vol > 100) vol = 100;
            rg_audio_set_volume(vol);
            ble_key &= ~(RG_KEY_VOL_UP | RG_KEY_VOL_DOWN);
        }
        keys |= ble_key;

        if (wait_a_release && !(keys & RG_KEY_A))
            wait_a_release = false;

        if (idle_ms > 250 && (keys & (RG_KEY_B | RG_KEY_START)))
        {
            RG_LOGI("Boot animation skipped on launchpad at %d ms\n", idle_ms);
            skipped = true;
            break;
        }

        if (!wait_a_release && (keys & RG_KEY_A))
        {
            rg_haptic_play_effect(1); // crisp confirmation click
            RG_LOGI("Boot animation A pressed after %d ms — launching!\n", idle_ms);
            t_launch = rg_system_timer();
            break;
        }

        draw_mars_bg(canvas, stars, idle_ms, 0.0f, 0.0f, 256);
        blit_grid_frame(canvas, &g_saturn, 0, 12, 18);
        put_px(canvas, 138, 28, c_earth); // tiny pale-blue Earth dot in Martian sky!
        fill_circle(canvas, 48, 52, 2, c_pred);

        draw_mars_terrain(canvas, &g_pad, 0, false, ((idle_ms / 260) & 1) != 0);
        blit_grid_frame(canvas, &g_rocket, 0, (CW - g_rocket.frame_w) / 2, 83 - g_rocket.frame_h);

        // Cute green Martian waving hello next to the launchpad!
        int mframe = ((idle_ms / 520) & 1);
        blit_grid_frame(canvas, &g_martian, mframe, 120, 62);

        // Firmware version top-left before pressing A
        draw_text_1x_outlined_pos_alpha(canvas, 4, 4, ver_str, c_silver, c_black, 256, false);

        // Crisp floating borderless outlined "Appuyez sur A" pulsing white <-> warm gold
        uint16_t prompt_col = ((idle_ms / 420) & 1) ? c_gold : c_white;
        draw_text_1x_outlined(canvas, 101, _("Press A"), prompt_col, c_black);

        upscale_and_push(canvas, fb320, 256);
        if (replay_fade_pending)
        {
            replay_fade_pending = false;
            rg_display_fade_backlight(target_bl, 700);
        }

        frames_drawn++;
        int64_t next_frame_time = t_idle_start + (int64_t)frames_drawn * FRAME_US;
        int64_t remain = next_frame_time - rg_system_timer();
        if (remain > 2000)
            rg_task_delay((uint32_t)(remain / 1000));
    }

    // =====================================================================
    // Stage B — Mars Launch -> Moon Explosion -> ASTROGO -> Glide + Démarrage
    // =====================================================================
    int last_rumble_lvl = 0;
    uint16_t haptic_fired = 0;
    bool boom_spawned = false;
    int anim_frames = 0;
    bool wait_skip_release = true;

    if (!skipped)
    {
        // Start synchronized 8-bit soundtrack immediately on pressing A
        audio_started = true;
        rg_audio_set_mute(false);
        audio_stop = false;
        audio_finished = false;
#ifdef ESP_PLATFORM
        if (xTaskCreatePinnedToCore(&boot_audio_task, "boot_audio", 4096, NULL, RG_TASK_PRIORITY_3, NULL, 0) != pdPASS)
        {
            audio_finished = true;
            RG_LOGW("Failed to start boot audio task\n");
        }
#else
        audio_finished = true;
#endif
    }

    while (!skipped)
    {
        int a_ms = (int)((rg_system_timer() - t_launch) / 1000);
        if (a_ms >= POST_A_TOTAL_MS)
            break;

        ble_companion_process_ui_requests();
        if (ble_companion_has_pending_action())
        {
            RG_LOGI("Boot animation interrupted by BLE action at a_ms=%d\n", a_ms);
            break;
        }
        uint32_t keys = rg_input_read_gamepad();
        uint32_t ble_key = ble_companion_consume_keys();
        if (ble_key & (RG_KEY_VOL_UP | RG_KEY_VOL_DOWN))
        {
            int vol = rg_audio_get_volume() + ((ble_key & RG_KEY_VOL_UP) ? 5 : -5);
            if (vol < 0) vol = 0;
            if (vol > 100) vol = 100;
            rg_audio_set_volume(vol);
            ble_key &= ~(RG_KEY_VOL_UP | RG_KEY_VOL_DOWN);
        }
        keys |= ble_key;
        if (wait_skip_release && !(keys & (RG_KEY_B | RG_KEY_START)))
            wait_skip_release = false;
        if (!wait_skip_release && (keys & (RG_KEY_B | RG_KEY_START)))
        {
            RG_LOGI("Boot animation skipped at a_ms=%d\n", a_ms);
            break;
        }

        // Synchronized Coin-ERM haptic choreography
        // Keep ~80 ms gaps between rumble stops and one-shot effects
        int target_rumble = 0;
        if (a_ms >= 960 && a_ms < 1260)
            target_rumble = 95;
        else if (a_ms >= 1260 && a_ms < 1580)
            target_rumble = 75;
        else if (a_ms >= 1580 && a_ms < 1820)
            target_rumble = 50;
        else if (a_ms >= 1820 && a_ms < 2000)
            target_rumble = 25;
        else if (a_ms >= 3850 && a_ms < 4220)
            target_rumble = 40; // rising approach rumble (80 ms gap before 4300 impact!)
        else if (a_ms >= 4380 && a_ms < 4700)
            target_rumble = 100; // heavy Moon explosion rumble!
        else if (a_ms >= 4700 && a_ms < 4950)
            target_rumble = 65;
        else if (a_ms >= 4950 && a_ms < 5150)
            target_rumble = 35;

        if (target_rumble != last_rumble_lvl)
        {
            rg_haptic_set_rumble(target_rumble > 0, (uint8_t)target_rumble);
            last_rumble_lvl = target_rumble;
        }

        if (!(haptic_fired & (1 << 0)) && a_ms >= 80)   { rg_haptic_play_effect(6); haptic_fired |= (1 << 0); } // "3" tick
        if (!(haptic_fired & (1 << 1)) && a_ms >= 320)  { rg_haptic_play_effect(5); haptic_fired |= (1 << 1); } // "2" tick
        if (!(haptic_fired & (1 << 2)) && a_ms >= 640)  { rg_haptic_play_effect(1); haptic_fired |= (1 << 2); } // "1" strong click
        if (!(haptic_fired & (1 << 3)) && a_ms >= 4300) { rg_haptic_play_effect(1); haptic_fired |= (1 << 3); } // Moon impact shock!
        if (!(haptic_fired & (1 << 4)) && a_ms >= 5700) { rg_haptic_play_effect(1); haptic_fired |= (1 << 4); } // ASTROGO pop-in

        // Parallax scroll offset & Mars-to-space atmospheric blend
        float scroll_dx = 0.0f, scroll_dy = 0.0f;
        int mars_mix = 0;
        if (a_ms < 960)
        {
            mars_mix = 256;
        }
        else if (a_ms < 2000)
        {
            float u = (float)(a_ms - 960) / 1040.0f;
            scroll_dy = u * u * 55.0f;
            mars_mix = (int)((1.0f - u) * 256.0f);
        }
        else if (a_ms < 4300)
        {
            float u = (float)(a_ms - 2000) / 2300.0f;
            scroll_dx = u * 90.0f;
            scroll_dy = 55.0f + u * 85.0f;
        }
        else
        {
            scroll_dx = 90.0f;
            scroll_dy = 140.0f;
        }

        // Camera shake during Moon explosion (4300..4800 ms)
        int cam_dx = 0, cam_dy = 0;
        if (a_ms >= 4300 && a_ms < 4800)
        {
            int amp = 4 - ((a_ms - 4300) * 4) / 500;
            if (amp < 1)
                amp = 1;
            cam_dx = ((anim_frames & 1) ? amp : -amp);
            cam_dy = ((anim_frames & 2) ? amp : -amp) / 2;
        }

        draw_mars_bg(canvas, stars, a_ms, scroll_dx, scroll_dy, mars_mix);

        // Saturn & accent planets
        int sat_x = 12 - (int)(scroll_dx * 0.14f) + cam_dx;
        int sat_y = 18 + (int)(scroll_dy * 0.06f) + cam_dy;
        if (sat_x < -34)
            sat_x += 196;
        if (sat_y > 125)
            sat_y -= 130;
        blit_grid_frame(canvas, &g_saturn, 0, sat_x, sat_y);
        if (mars_mix > 0)
            put_px(canvas, 138, 28 + (int)(scroll_dy * 0.04f), c_earth);
        else
            fill_circle(canvas, 134 - (int)(scroll_dx * 0.1f) + cam_dx, 40 + (int)(scroll_dy * 0.08f) + cam_dy, 4, c_pblue);
        fill_circle(canvas, 48 - (int)(scroll_dx * 0.08f) + cam_dx, 52 + (int)(scroll_dy * 0.05f) + cam_dy, 2, c_pred);

        // Moon settles at (106, 18) -> center (124, 36)
        int moon_x = 106 + cam_dx;
        int moon_y = 18 + cam_dy;
        if (a_ms >= 2000 && a_ms < 4300)
        {
            float mu = fminf(1.0f, (float)(a_ms - 2000) / 1400.0f);
            float ease = 1.0f - (1.0f - mu) * (1.0f - mu);
            moon_x = 106 + (int)((1.0f - ease) * 38.0f);
            moon_y = 18 - (int)((1.0f - ease) * 20.0f);
            blit_grid_frame(canvas, &g_moon, 0, moon_x, moon_y);
        }
        else if (a_ms >= 4300)
        {
            blit_grid_frame(canvas, &g_moon, 0, moon_x, moon_y);
            draw_moon_crater(canvas, moon_x + 18, moon_y + 18);
        }

        // Update particles
        for (int i = 0; i < NUM_SMOKE; ++i)
        {
            if (!smoke[i].active)
                continue;
            smoke[i].x += smoke[i].vx;
            smoke[i].y += smoke[i].vy;
            smoke[i].r += (smoke[i].kind == 2) ? 0.12f : 0.18f;
            smoke[i].age++;
            if (smoke[i].age >= smoke[i].max_age)
                smoke[i].active = false;
        }
        for (int i = 0; i < NUM_FW_SPARKS; ++i)
        {
            if (!sparks[i].active)
                continue;
            sparks[i].x += sparks[i].vx;
            sparks[i].y += sparks[i].vy;
            sparks[i].vy += 0.055f;
            sparks[i].vx *= 0.96f;
            sparks[i].age++;
            if (sparks[i].age >= sparks[i].max_age)
                sparks[i].active = false;
        }

        int fade = 256;

        if (a_ms < 2000)
        {
            // Phase 1: Countdown 3 -> 2 -> 1 -> LIFT OFF! on Mars with cheering Martian
            int shake_x = (a_ms >= 960 && a_ms < 1650) ? (((anim_frames & 1) ? 1 : -1) * (a_ms < 1300 ? 2 : 1)) : 0;
            float u = (a_ms >= 960) ? (float)(a_ms - 960) / 1040.0f : 0.0f;
            int pad_off = (int)(u * u * 48.0f);
            draw_mars_terrain(canvas, &g_pad, pad_off, a_ms >= 960, ((a_ms / 160) & 1) != 0);

            int mframe = (a_ms < 960) ? ((a_ms / 260) & 1) : (2 + ((anim_frames / 4) & 1));
            blit_grid_frame(canvas, &g_martian, mframe, 120, 62 + pad_off);

            int rx = (CW - g_rocket.frame_w) / 2 + shake_x;
            int ry = 83 - g_rocket.frame_h - (int)(u * u * 70.0f);

            if (a_ms >= 960)
            {
                if (anim_frames % 2 == 0)
                {
                    int base_y = 82 + pad_off;
                    spawn_smoke(smoke, (float)(CW / 2) + rng_f(-10, 10), (float)base_y,
                                rng_f(-1.2f, 1.2f), rng_f(-0.3f, 0.3f), rng_f(3.0f, 5.0f), 20, 0);
                    if (a_ms < 1560)
                        spawn_smoke(smoke, (float)(CW / 2) + rng_f(-6, 6), (float)base_y - 2,
                                    rng_f(-0.9f, 0.9f), rng_f(-0.6f, 0.1f), rng_f(2.0f, 3.5f), 12, 1);
                }
                for (int i = 0; i < NUM_SMOKE; ++i)
                {
                    if (!smoke[i].active)
                        continue;
                    float life = (float)smoke[i].age / (float)smoke[i].max_age;
                    draw_smoke_puff(canvas, (int)smoke[i].x, (int)smoke[i].y, (int)smoke[i].r, life, smoke[i].kind);
                }
                blit_grid_frame(canvas, &g_flame, anim_frames & 3, rx + (g_rocket.frame_w - g_flame.frame_w) / 2, ry + g_rocket.frame_h - 3);
            }

            blit_grid_frame(canvas, &g_rocket, 0, rx, ry);

            if (a_ms < 320)
            {
                int pop = (a_ms < 100) ? a_ms / 35 : 0;
                draw_text_2x_outlined(canvas, 96 - pop, "3", c_white, c_cyan, c_black);
            }
            else if (a_ms < 640)
            {
                int pop = (a_ms < 420) ? (a_ms - 320) / 35 : 0;
                draw_text_2x_outlined(canvas, 96 - pop, "2", c_white, c_gold, c_black);
            }
            else if (a_ms < 960)
            {
                int pop = (a_ms < 740) ? (a_ms - 640) / 35 : 0;
                draw_text_2x_outlined(canvas, 96 - pop, "1", c_gold, c_oran, c_black);
            }
            else
            {
                uint16_t top = (anim_frames & 2) ? c_white : c_gold;
                uint16_t bot = (anim_frames & 2) ? c_gold : c_oran;
                draw_text_2x_outlined(canvas, 95, "LIFT OFF!", top, bot, c_black);
            }
        }
        else if (a_ms < 4300)
        {
            // Phase 2: Diagonal 45° flight straight into the Moon center (124, 36)!
            float u = (float)(a_ms - 2000) / 2300.0f;
            float accel = u * u * 0.45f + u * 0.55f;
            int rx = (int)(22.0f + accel * (112.0f - 22.0f));
            int ry = (int)(74.0f + accel * (20.0f - 74.0f));

            if (anim_frames % 2 == 0)
                spawn_smoke(smoke, (float)(rx + 2), (float)(ry + g_rocket.frame_h - 6),
                            rng_f(-1.8f, -1.1f), rng_f(1.1f, 1.8f), rng_f(2.0f, 3.6f), 24, 0);

            for (int i = 0; i < NUM_SMOKE; ++i)
            {
                if (!smoke[i].active)
                    continue;
                float life = (float)smoke[i].age / (float)smoke[i].max_age;
                draw_smoke_puff(canvas, (int)smoke[i].x, (int)smoke[i].y, (int)smoke[i].r, life, 0);
            }

            draw_diagonal_flame(canvas, rx + 4, ry + g_rocket.frame_h - 8, anim_frames);
            blit_grid_frame(canvas, &g_rocket, 1, rx, ry);
        }
        else if (a_ms < 5600)
        {
            // Phase 3: BIG 8-bit Explosion right on the Moon!
            int exp_ms = a_ms - 4300;
            if (!boom_spawned)
            {
                spawn_explosion_debris(sparks, smoke, 124.0f, 36.0f);
                boom_spawned = true;
            }

            if (exp_ms >= 220 && exp_ms < 1050 && (anim_frames % 4 == 0))
                spawn_smoke(smoke, 124.0f + rng_f(-8.0f, 8.0f), 36.0f + rng_f(-6.0f, 6.0f),
                            rng_f(-0.35f, 0.35f), rng_f(-0.55f, -0.15f), rng_f(2.5f, 4.0f), 28, 2);

            for (int i = 0; i < NUM_SMOKE; ++i)
            {
                if (!smoke[i].active)
                    continue;
                float life = (float)smoke[i].age / (float)smoke[i].max_age;
                draw_smoke_puff(canvas, (int)smoke[i].x + cam_dx, (int)smoke[i].y + cam_dy, (int)smoke[i].r, life, smoke[i].kind);
            }

            draw_explosion_fireball(canvas, 124 + cam_dx, 36 + cam_dy, exp_ms);

            for (int i = 0; i < NUM_FW_SPARKS; ++i)
            {
                if (!sparks[i].active)
                    continue;
                int sx = (int)sparks[i].x + cam_dx;
                int sy = (int)sparks[i].y + cam_dy;
                uint16_t sc = (sparks[i].age > sparks[i].max_age - 6 && (anim_frames & 1)) ? c_white : sparks[i].color_be;
                put_px(canvas, sx, sy, sc);
                if (sparks[i].age < 12)
                {
                    put_px(canvas, sx + 1, sy, sc);
                    put_px(canvas, sx, sy + 1, sc);
                }
            }

            if (exp_ms < 90)
            {
                if (exp_ms < 45)
                {
                    for (int i = 0; i < CW * CH; ++i)
                        canvas[i] = c_flash;
                }
                else
                {
                    fill_circle(canvas, 124, 36, 48, c_flash);
                }
            }
        }
        else
        {
            // Phase 4 (5600..10800 ms): Unified finale!
            // Darkened space + fireworks + stylized ASTROGO hero hold -> upward glide -> faded-in "Démarrage"
            if (anim_frames % 10 == 0 && a_ms < 8200)
                spawn_smoke(smoke, 124.0f + rng_f(-4.0f, 4.0f), 32.0f, rng_f(-0.2f, 0.2f), -0.35f, 2.5f, 24, 2);

            for (int i = 0; i < NUM_SMOKE; ++i)
            {
                if (!smoke[i].active)
                    continue;
                float life = (float)smoke[i].age / (float)smoke[i].max_age;
                draw_smoke_puff(canvas, (int)smoke[i].x, (int)smoke[i].y, (int)smoke[i].r, life, smoke[i].kind);
            }

            // Smoothly darken entire background behind ASTROGO (256 -> 76 over 240 ms)
            int du = RG_MIN(240, a_ms - 5600);
            int bg_dim = 256 - (du * (256 - 76)) / 240;
            for (int i = 0; i < CW * CH; ++i)
                canvas[i] = dim565be(canvas[i], bg_dim);

            draw_logo_finale(canvas, sparks, &g_logo, a_ms, anim_frames);

            // Fade in "Démarrage" + spinner BELOW it + version at very bottom (8250..8750 ms)
            if (a_ms >= 8250)
            {
                int spin_alpha = RG_MIN(256, ((a_ms - 8250) * 256) / 500);
                draw_text_1x_outlined_alpha(canvas, 58, _("Starting"), c_white, c_black, spin_alpha);
                draw_spinner_12_alpha(canvas, CW / 2, 82, 9, ((a_ms - 8250) / 85) % 12, spin_alpha);
                draw_text_1x_outlined_alpha(canvas, 109, ver_str, c_silver, c_black, spin_alpha);
            }

            // Smooth whole-screen fade-to-black into Retro-Go Launcher (10450..10800 ms)
            if (a_ms > POST_A_TOTAL_MS - 350)
                fade = ((POST_A_TOTAL_MS - a_ms) * 256) / 350;
        }

        upscale_and_push(canvas, fb320, fade);
        anim_frames++;
        frames_drawn++;
        int64_t next_frame_time = t_launch + (int64_t)anim_frames * FRAME_US;
        int64_t remain = next_frame_time - rg_system_timer();
        if (remain > 2000)
            rg_task_delay((uint32_t)(remain / 1000));
    }

    if (last_rumble_lvl > 0)
        rg_haptic_set_rumble(false, 0);

    rg_display_fade_backlight(target_bl, 150);

    if (audio_started)
    {
        audio_stop = true;
        for (int i = 0; i < 50 && !audio_finished; ++i)
            rg_task_delay(10);
        rg_audio_set_mute(prev_mute);
    }

    free(sd_wav_buf);
    sd_wav_buf = NULL;
    sd_wav_len = 0;

    rg_input_wait_for_key(RG_KEY_A | RG_KEY_B | RG_KEY_START | RG_KEY_SELECT, false, 400);

    int elapsed_ms = skipped ? (int)((rg_system_timer() - t_idle_start) / 1000)
                             : (int)((rg_system_timer() - t_launch) / 1000);
    int counted = skipped ? frames_drawn : anim_frames;
    float fps = (elapsed_ms > 0) ? ((float)counted * 1000.0f / (float)elapsed_ms) : 0.0f;
    RG_LOGI("Boot animation finished (%d frames in %d ms, %.1f FPS)\n", counted, elapsed_ms, fps);

    free_grid(&g_rocket);
    free_grid(&g_flame);
    free_grid(&g_martian);
    free_grid(&g_pad);
    free_grid(&g_moon);
    free_grid(&g_saturn);
    free_grid(&g_logo);
    free(stars);
    free(smoke);
    free(sparks);
    free(canvas);
    free(fb320);

    rg_display_clear(C_BLACK);
}

// =========================================================================
// Zero-cost RGB565-LE helpers for the Astro-Go Launcher UI
// =========================================================================

static inline uint16_t bswap16(uint16_t v)
{
    return (uint16_t)((v << 8) | (v >> 8));
}

static inline uint16_t dim565le(uint16_t c, int scale256)
{
    if (scale256 >= 255)
        return c;
    if (scale256 <= 0)
        return 0;
    uint32_t r = ((c >> 11) & 0x1F) * (uint32_t)scale256 >> 8;
    uint32_t g = ((c >> 5) & 0x3F) * (uint32_t)scale256 >> 8;
    uint32_t b = (c & 0x1F) * (uint32_t)scale256 >> 8;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

static void blit_static_grid_le(uint16_t *fb_le, int fb_w, int fb_h, const boot_static_grid_t *src,
                                int frame_idx, int dx, int dy, int max_rows, int dim256)
{
    if (!fb_le || !src || src->num_frames <= 0)
        return;
    if (frame_idx < 0)
        frame_idx = 0;
    else if (frame_idx >= src->num_frames)
        frame_idx = src->num_frames - 1;
    int gw = src->frame_w;
    int gh = (max_rows > 0 && max_rows < src->frame_h) ? max_rows : src->frame_h;
    int sheet_w = gw * src->num_frames;
    int sx_base = frame_idx * gw;
    int x0 = RG_MAX(0, dx);
    int y0 = RG_MAX(0, dy);
    int x1 = RG_MIN(fb_w, dx + gw);
    int y1 = RG_MIN(fb_h, dy + gh);

    for (int y = y0; y < y1; ++y)
    {
        int sy = y - dy;
        const uint8_t *srow = src->pixels + sy * sheet_w + sx_base;
        uint16_t *drow = fb_le + y * fb_w;
        for (int x = x0; x < x1; ++x)
        {
            uint8_t idx = srow[x - dx];
            if (idx > 0 && idx <= src->palette_len)
            {
                uint16_t col = bswap16(src->palette_be[idx - 1]);
                drow[x] = (dim256 < 255) ? dim565le(col, dim256) : col;
            }
        }
    }
}

void boot_anim_blit_logo_le(uint16_t *fb_le, int fb_w, int fb_h, int dx, int dy, bool title_only)
{
    blit_static_grid_le(fb_le, fb_w, fb_h, &boot_grid_logo, 0, dx, dy, title_only ? 24 : 0, 256);
}

void boot_anim_blit_saturn_le(uint16_t *fb_le, int fb_w, int fb_h, int dx, int dy, int dim256)
{
    blit_static_grid_le(fb_le, fb_w, fb_h, &boot_grid_saturn, 0, dx, dy, 0, dim256);
}

void boot_anim_blit_moon_le(uint16_t *fb_le, int fb_w, int fb_h, int dx, int dy, int dim256)
{
    blit_static_grid_le(fb_le, fb_w, fb_h, &boot_grid_moon, 0, dx, dy, 0, dim256);
}

void boot_anim_blit_martian_le(uint16_t *fb_le, int fb_w, int fb_h, int dx, int dy, int frame)
{
    blit_static_grid_le(fb_le, fb_w, fb_h, &boot_grid_martian_grid, frame, dx, dy, 0, 256);
}

void boot_anim_draw_text5x7_le(uint16_t *fb_le, int fb_w, int fb_h, int x, int y,
                               const char *str, uint16_t fg_le, uint16_t shadow_le, bool centered)
{
    if (!fb_le || !str || !str[0])
        return;
    int len = (int)strlen(str);
    if (centered)
        x = (fb_w - (len * 6 - 1)) / 2;

    for (int i = 0; i < len; ++i)
    {
        const uint8_t *rows = find_glyph((uint8_t)str[i]);
        int gx = x + i * 6;
        if (shadow_le != 0)
        {
            for (int r = 0; r < 7; ++r)
                for (int c = 0; c < 5; ++c)
                    if (rows[r] & (1 << (4 - c)))
                    {
                        int px = gx + c + 1;
                        int py = y + r + 1;
                        if ((unsigned)px < (unsigned)fb_w && (unsigned)py < (unsigned)fb_h)
                            fb_le[py * fb_w + px] = shadow_le;
                    }
        }
        for (int r = 0; r < 7; ++r)
            for (int c = 0; c < 5; ++c)
                if (rows[r] & (1 << (4 - c)))
                {
                    int px = gx + c;
                    int py = y + r;
                    if ((unsigned)px < (unsigned)fb_w && (unsigned)py < (unsigned)fb_h)
                        fb_le[py * fb_w + px] = fg_le;
                }
    }
}
