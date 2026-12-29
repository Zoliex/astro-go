#include "usb_msc.h"

#include <rg_system.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ble_companion.h"
#include "bitmaps/ui_buttons.h"
#include "boot_anim.h"
#include "gui.h"
#include "ui_assets.h"
#include "webui.h"

#if defined(ESP_PLATFORM) && defined(CONFIG_TINYUSB_MSC_ENABLED)
#include <driver/sdspi_host.h>
#include <esp_private/usb_phy.h>
#include <sdmmc_cmd.h>
#include "class/msc/msc_device.h"
#include "tinyusb.h"
#define ASTRO_USB_MSC_SUPPORTED 1
#else
#define ASTRO_USB_MSC_SUPPORTED 0
#endif

// Exact RGB565-LE palette matching the Astro-Go boot animation & cosmic UI
#define MSC_RGB565(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
#define MSC_C_SPACE     MSC_RGB565(6, 9, 22)
#define MSC_C_PANEL     MSC_RGB565(14, 22, 48)
#define MSC_C_PANEL_HI  MSC_RGB565(22, 34, 72)
#define MSC_C_SEL_BG    MSC_RGB565(32, 58, 118)
#define MSC_C_BTN_BG    MSC_RGB565(18, 28, 58)
#define MSC_C_BORDER    MSC_RGB565(56, 84, 140)
#define MSC_C_CYAN      MSC_RGB565(88, 228, 252)
#define MSC_C_CYAN_DIM  MSC_RGB565(36, 128, 184)
#define MSC_C_GOLD      MSC_RGB565(252, 224, 76)
#define MSC_C_MARS      MSC_RGB565(232, 100, 40)
#define MSC_C_GREEN     MSC_RGB565(68, 204, 88)
#define MSC_C_RED       MSC_RGB565(232, 64, 64)
#define MSC_C_WHITE     MSC_RGB565(248, 244, 236)
#define MSC_C_SILVER    MSC_RGB565(148, 168, 204)
#define MSC_C_DIM       MSC_RGB565(72, 88, 120)
#define MSC_C_SHADOW    MSC_RGB565(4, 6, 14)

static inline void fb_fill_rect(uint16_t *fb, int fw, int fh, int x, int y, int w, int h, uint16_t col)
{
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = (x + w > fw) ? fw : (x + w);
    int y1 = (y + h > fh) ? fh : (y + h);
    for (int py = y0; py < y1; ++py)
    {
        uint16_t *row = fb + py * fw;
        for (int px = x0; px < x1; ++px)
            row[px] = col;
    }
}

static inline void fb_draw_border(uint16_t *fb, int fw, int fh, int x, int y, int w, int h, int t, uint16_t col)
{
    fb_fill_rect(fb, fw, fh, x, y, w, t, col);
    fb_fill_rect(fb, fw, fh, x, y + h - t, w, t, col);
    fb_fill_rect(fb, fw, fh, x, y, t, h, col);
    fb_fill_rect(fb, fw, fh, x + w - t, y, t, h, col);
}

static void fb_blit_icon_scaled(uint16_t *fb, int fw, int fh, const ui_icon_t *icon, int dx, int dy, int scale)
{
    if (!icon || scale <= 0)
        return;
    for (int sy = 0; sy < icon->h; ++sy)
    {
        const uint8_t *src_row = icon->pixels + sy * icon->w;
        for (int sx = 0; sx < icon->w; ++sx)
        {
            uint8_t idx = src_row[sx];
            if (idx == 0)
                continue;
            uint16_t col = icon->palette_le[idx - 1];
            fb_fill_rect(fb, fw, fh, dx + sx * scale, dy + sy * scale, scale, scale, col);
        }
    }
}

static void fb_blit_btn_icon(uint16_t *fb, int fw, int fh, const ui_btn_icon_t *icon, int dx, int dy)
{
    if (!fb || !icon || !icon->pixels || !icon->palette_le)
        return;
    for (int sy = 0; sy < icon->h; ++sy)
    {
        int py = dy + sy;
        if ((unsigned)py >= (unsigned)fh)
            continue;
        const uint8_t *srow = icon->pixels + sy * icon->w;
        uint16_t *drow = fb + py * fw;
        for (int sx = 0; sx < icon->w; ++sx)
        {
            uint8_t idx = srow[sx];
            if (idx == 0 || idx > icon->palette_len)
                continue;
            int px = dx + sx;
            if ((unsigned)px >= (unsigned)fw)
                continue;
            drow[px] = icon->palette_le[idx - 1];
        }
    }
}

static void fb_draw_stars(uint16_t *fb, int fw, int fh, int phase)
{
    static const struct { uint16_t x, y; uint8_t b; } stars[] = {
        {18, 16, 2}, {44, 38, 0}, {72, 12, 1}, {98, 46, 0}, {132, 18, 2},
        {178, 14, 0}, {214, 34, 1}, {246, 12, 2}, {278, 28, 0}, {302, 16, 1},
        {14, 78, 1}, {298, 86, 2}, {20, 148, 0}, {304, 142, 0}, {16, 206, 2},
        {64, 218, 1}, {118, 226, 0}, {198, 224, 1}, {254, 216, 2}, {294, 204, 0},
        {38, 114, 0}, {282, 118, 1}, {56, 182, 0}, {268, 178, 0},
    };
    for (size_t i = 0; i < sizeof(stars) / sizeof(stars[0]); ++i)
    {
        int sx = stars[i].x % fw;
        int sy = stars[i].y % fh;
        int tw = ((phase >> 3) + (int)i) & 3;
        uint16_t col = (stars[i].b == 2 || tw == 0) ? MSC_C_WHITE : (stars[i].b == 1 ? MSC_C_SILVER : MSC_C_DIM);
        fb[sy * fw + sx] = col;
    }
}

static inline uint16_t fb_blend565(uint16_t dst, uint16_t src, uint8_t alpha)
{
    if (alpha >= 255) return src;
    if (alpha == 0) return dst;
    uint32_t inv = 255 - alpha;
    uint32_t r = (((dst >> 11) & 0x1F) * inv + ((src >> 11) & 0x1F) * alpha) >> 8;
    uint32_t g = (((dst >> 5) & 0x3F) * inv + ((src >> 5) & 0x3F) * alpha) >> 8;
    uint32_t b = ((dst & 0x1F) * inv + (src & 0x1F) * alpha) >> 8;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

static void fb_draw_soft_divider(uint16_t *fb, int fw, int fh, int x0, int x1, int y,
                                 uint16_t edge_col, uint16_t mid_col)
{
    if (!fb || (unsigned)y >= (unsigned)fh || x1 <= x0)
        return;
    int cx = (x0 + x1) / 2;
    int half = (x1 - x0) / 2;
    if (half < 1) half = 1;
    uint16_t *row = fb + y * fw;
    for (int x = x0; x <= x1; ++x)
    {
        if ((unsigned)x >= (unsigned)fw)
            continue;
        int dist = x > cx ? (x - cx) : (cx - x);
        uint8_t t = (uint8_t)(255 - (dist * 255) / half);
        row[x] = fb_blend565(edge_col, mid_col, t);
    }
}

static inline int fb_pill_inset(int dy, int h)
{
    int d = (dy < h - 1 - dy) ? dy : (h - 1 - dy);
    if (h >= 16)
    {
        if (d == 0) return 4;
        if (d == 1) return 2;
        if (d == 2 || d == 3) return 1;
        return 0;
    }
    if (d == 0) return 2;
    if (d == 1) return 1;
    return 0;
}

static void fb_draw_pill(uint16_t *fb, int fw, int fh, int x, int y, int w, int h,
                         uint16_t border_col, uint16_t fill_top, uint16_t fill_bot, uint16_t sheen_col)
{
    if (!fb || w < 8 || h < 6)
        return;
    for (int dy = 0; dy < h; ++dy)
    {
        int py = y + dy;
        if ((unsigned)py >= (unsigned)fh)
            continue;
        int inset = fb_pill_inset(dy, h);
        int prev_inset = (dy > 0) ? fb_pill_inset(dy - 1, h) : inset;
        int next_inset = (dy + 1 < h) ? fb_pill_inset(dy + 1, h) : inset;
        int outer_step = prev_inset > next_inset ? prev_inset : next_inset;
        uint8_t grad_t = (h > 1) ? (uint8_t)((dy * 255) / (h - 1)) : 0;
        uint16_t fill = (fill_top == fill_bot) ? fill_top : fb_blend565(fill_top, fill_bot, grad_t);
        uint16_t *row = fb + py * fw;

        for (int dx = inset; dx < w - inset; ++dx)
        {
            int px = x + dx;
            if ((unsigned)px >= (unsigned)fw)
                continue;
            bool is_top_bot = (dy == 0 || dy == h - 1);
            bool is_side = (dx == inset || dx == w - inset - 1 || dx < outer_step || dx >= w - outer_step);
            if (is_top_bot || is_side)
                row[px] = border_col;
            else if (dy == 1 && sheen_col != 0xFFFF && dx >= inset + 1 && dx < w - inset - 1)
                row[px] = sheen_col;
            else
                row[px] = fill;
        }
    }
}

static void fb_draw_pill_shadow(uint16_t *fb, int fw, int fh, int x, int y, int w, int h, uint8_t alpha)
{
    if (!fb || w < 8 || h < 6)
        return;
    for (int dy = 0; dy < h; ++dy)
    {
        int py = y + dy;
        if ((unsigned)py >= (unsigned)fh)
            continue;
        int inset = fb_pill_inset(dy, h);
        uint16_t *row = fb + py * fw;
        for (int dx = inset; dx < w - inset; ++dx)
        {
            int px = x + dx;
            if ((unsigned)px >= (unsigned)fw)
                continue;
            row[px] = fb_blend565(row[px], MSC_C_SHADOW, alpha);
        }
    }
}

static void fb_draw_cosmic_panel(uint16_t *fb, int fw, int fh, int x, int y, int w, int h, uint16_t border_col)
{
    uint16_t c_bd = border_col ? border_col : MSC_RGB565(76, 126, 204);
    fb_draw_pill(fb, fw, fh, x, y, w, h, c_bd, MSC_C_PANEL, MSC_RGB565(10, 16, 36), MSC_RGB565(36, 56, 100));
}

static void draw_popup_overlay(uint16_t *fb, int fw, int fh)
{
    const int bw = (fw >= 264) ? 232 : (fw - 20);
    const int bh = 98;
    const int bx = (fw - bw) / 2;
    const int by = (fh - bh) / 2;

    // Subtle soft dim across backdrop + translucent drop shadow behind card
    for (int i = 0; i < fw * fh; ++i)
        fb[i] = fb_blend565(fb[i], MSC_C_SPACE, 110);
    fb_draw_pill_shadow(fb, fw, fh, bx + 3, by + 3, bw, bh, 175);

    // Smooth rounded cosmic panel
    fb_draw_cosmic_panel(fb, fw, fh, bx, by, bw, bh, MSC_RGB565(92, 152, 232));

    // Top row: USB icon + crisp Astro 8-bit title & subtitle
    fb_blit_icon_scaled(fb, fw, fh, &ui_icon_usb_logo, bx + 16, by + 13, 1);

    // Soft fading divider across card
    fb_draw_soft_divider(fb, fw, fh, bx + 16, bx + bw - 16, by + 50, MSC_C_PANEL, MSC_RGB565(76, 132, 212));

    // Bottom row: 2 direct 1-tap side-by-side rounded pills
    const int gap = 8;
    const int btn_w = (bw - 24 - gap) / 2;
    const int btn_h = 26;
    const int btn_y = by + 60;
    const int bx0 = bx + 12;
    const int bx1 = bx0 + btn_w + gap;

    // Primary pill: [A] Clé USB
    fb_draw_pill(fb, fw, fh, bx0, btn_y, btn_w, btn_h,
                 MSC_RGB565(96, 176, 248),
                 MSC_RGB565(34, 66, 134),
                 MSC_RGB565(20, 40, 88),
                 MSC_RGB565(64, 112, 196));
    // Secondary pill: [B] Ignorer
    fb_draw_pill(fb, fw, fh, bx1, btn_y, btn_w, btn_h,
                 MSC_RGB565(56, 78, 124),
                 MSC_RGB565(22, 32, 62),
                 MSC_RGB565(14, 22, 44),
                 MSC_RGB565(38, 54, 96));

    rg_surface_t surf = {
        .width = fw,
        .height = fh,
        .stride = fw * 2,
        .format = RG_PIXEL_565_LE,
        .data = fb,
    };
    rg_gui_set_surface(&surf);

    rg_gui_draw_text(bx + 56, by + 13, bw - 68, "USB détecté", MSC_C_WHITE, C_TRANSPARENT, RG_TEXT_NO_PADDING);
    rg_gui_draw_text(bx + 56, by + 27, bw - 68, "Mode clé USB ?", MSC_C_SILVER, C_TRANSPARENT, RG_TEXT_NO_PADDING);

    // Center [A] + "Clé USB" inside left pill
    const char *lbl_a = "Clé USB";
    int wa = TEXT_RECT(lbl_a, 0).width;
    int ga = ui_btn_a.w + 5 + wa;
    int xa = bx0 + (btn_w - ga) / 2;
    fb_blit_btn_icon(fb, fw, fh, &ui_btn_a, xa, btn_y + (btn_h - ui_btn_a.h) / 2);
    rg_gui_draw_text(xa + ui_btn_a.w + 5, btn_y + 8, wa + 4, lbl_a, MSC_C_WHITE, C_TRANSPARENT, RG_TEXT_NO_PADDING);

    // Center [B] + "Ignorer" inside right pill
    const char *lbl_b = "Ignorer";
    int wb = TEXT_RECT(lbl_b, 0).width;
    int gb = ui_btn_b.w + 5 + wb;
    int xb = bx1 + (btn_w - gb) / 2;
    fb_blit_btn_icon(fb, fw, fh, &ui_btn_b, xb, btn_y + (btn_h - ui_btn_b.h) / 2);
    rg_gui_draw_text(xb + ui_btn_b.w + 5, btn_y + 8, wb + 4, lbl_b, MSC_C_SILVER, C_TRANSPARENT, RG_TEXT_NO_PADDING);

    rg_gui_set_surface(NULL);
}

#if ASTRO_USB_MSC_SUPPORTED

#define EPNUM_MSC           1
#define TUSB_DESC_TOTAL_LEN (TUD_CONFIG_DESC_LEN + TUD_MSC_DESC_LEN)

enum
{
    ITF_NUM_MSC = 0,
    ITF_NUM_TOTAL
};

enum
{
    EDPT_MSC_OUT = 0x01,
    EDPT_MSC_IN  = 0x81,
};

static const tusb_desc_device_t s_device_desc = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = TUSB_CLASS_MISC,
    .bDeviceSubClass = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = 0x303A,
    .idProduct = 0x4002,
    .bcdDevice = 0x0210,
    .iManufacturer = 0x01,
    .iProduct = 0x02,
    .iSerialNumber = 0x03,
    .bNumConfigurations = 0x01,
};

static const uint8_t s_msc_fs_cfg_desc[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL, 0, TUSB_DESC_TOTAL_LEN, 0, 500),
    TUD_MSC_DESCRIPTOR(ITF_NUM_MSC, 4, EDPT_MSC_OUT, EDPT_MSC_IN, 64),
};

static const char *s_string_desc_arr[] = {
    (const char[]){0x09, 0x04}, // 0: English (0x0409)
    "Astro-Go",                 // 1: Manufacturer
    "Astro-Go SD Card",         // 2: Product
    "ASTROGO-V210",             // 3: Serial
    "Astro-Go MSC",             // 4: MSC Interface
};

static char s_usb_serial[48] = "ASTROGO-V210";
static usb_phy_handle_t s_usj_phy = NULL;
static sdmmc_card_t *s_msc_card = NULL;
static volatile bool s_msc_mounted = false;
static volatile bool s_msc_ejected = false;
static volatile int64_t s_msc_last_io_us = 0;

// Direct synchronous TinyUSB MSC callbacks (replaces esp_tinyusb's async single-buffer layer)
void tud_mount_cb(void)
{
    s_msc_mounted = true;
    s_msc_ejected = false;
}

void tud_umount_cb(void)
{
    // NEVER mount FatFs from USB task context (caused crashes on disconnect/reconnect)
    s_msc_mounted = false;
}

void tud_msc_inquiry_cb(uint8_t lun, uint8_t vendor_id[8], uint8_t product_id[16], uint8_t product_rev[4])
{
    (void)lun;
    static const char vid[] = "Astro-Go";
    static const char pid[] = "Astro-Go SD Card";
    static const char rev[] = "2.1 ";
    memcpy(vendor_id, vid, 8);
    memcpy(product_id, pid, 16);
    memcpy(product_rev, rev, 4);
}

bool tud_msc_test_unit_ready_cb(uint8_t lun)
{
    if (!s_msc_card || s_msc_ejected)
    {
        tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x3A, 0x00);
        return false;
    }
    return true;
}

void tud_msc_capacity_cb(uint8_t lun, uint32_t *block_count, uint16_t *block_size)
{
    (void)lun;
    if (!s_msc_card)
    {
        *block_count = 0;
        *block_size = 512;
        return;
    }
    *block_count = (uint32_t)s_msc_card->csd.capacity;
    *block_size = (uint16_t)s_msc_card->csd.sector_size;
}

bool tud_msc_start_stop_cb(uint8_t lun, uint8_t power_condition, bool start, bool load_eject)
{
    (void)lun;
    (void)power_condition;
    if (load_eject && !start)
        s_msc_ejected = true;
    return true;
}

int32_t tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t offset, void *buffer, uint32_t bufsize)
{
    (void)offset;
    if (!s_msc_card || s_msc_ejected)
    {
        tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x3A, 0x00);
        return TUD_MSC_RET_ERROR;
    }

    uint32_t sec_size = s_msc_card->csd.sector_size;
    if (sec_size == 0 || (bufsize % sec_size) != 0)
        return TUD_MSC_RET_ERROR;

    size_t count = bufsize / sec_size;
    s_msc_last_io_us = rg_system_timer();
    esp_err_t err = sdmmc_read_sectors(s_msc_card, buffer, lba, count);
    if (err != ESP_OK)
    {
        rg_usleep(3000);
        err = sdmmc_read_sectors(s_msc_card, buffer, lba, count);
    }
    s_msc_last_io_us = rg_system_timer();
    if (err != ESP_OK)
    {
        tud_msc_set_sense(lun, SCSI_SENSE_MEDIUM_ERROR, 0x11, 0x00);
        return TUD_MSC_RET_ERROR;
    }
    return (int32_t)bufsize;
}

int32_t tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset, uint8_t *buffer, uint32_t bufsize)
{
    (void)offset;
    if (!s_msc_card || s_msc_ejected)
    {
        tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x3A, 0x00);
        return TUD_MSC_RET_ERROR;
    }

    uint32_t sec_size = s_msc_card->csd.sector_size;
    if (sec_size == 0 || (bufsize % sec_size) != 0)
        return TUD_MSC_RET_ERROR;

    size_t count = bufsize / sec_size;
    s_msc_last_io_us = rg_system_timer();
    // Synchronous write prevents single-buffer overwrite corruption during big (1GB+) copies
    esp_err_t err = sdmmc_write_sectors(s_msc_card, buffer, lba, count);
    if (err != ESP_OK)
    {
        // Retry once after brief erase-block recovery pause
        rg_usleep(5000);
        err = sdmmc_write_sectors(s_msc_card, buffer, lba, count);
    }
    s_msc_last_io_us = rg_system_timer();
    if (err != ESP_OK)
    {
        tud_msc_set_sense(lun, SCSI_SENSE_MEDIUM_ERROR, 0x0C, 0x00);
        return TUD_MSC_RET_ERROR;
    }
    return (int32_t)bufsize;
}

int32_t tud_msc_scsi_cb(uint8_t lun, uint8_t const scsi_cmd[16], void *buffer, uint16_t bufsize)
{
    (void)buffer;
    (void)bufsize;
    switch (scsi_cmd[0])
    {
    case SCSI_CMD_PREVENT_ALLOW_MEDIUM_REMOVAL: // 0x1E
    case 0x35:                                  // SYNCHRONIZE_CACHE_10 (writes are already synchronous!)
        return 0;
    default:
        tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x20, 0x00);
        return -1;
    }
}

static void draw_eject_button(uint16_t *fb, int fw, int fh, int hx, int hy, int hw, int hh, bool stopping)
{
    int bx = hx;
    int by = hy + (stopping ? 1 : 0);

    uint16_t c_border = stopping ? MSC_C_GOLD : MSC_RGB565(96, 176, 248);
    uint16_t c_top    = stopping ? MSC_RGB565(148, 54, 34) : MSC_RGB565(34, 66, 134);
    uint16_t c_bot    = stopping ? MSC_RGB565(96, 30, 20)  : MSC_RGB565(20, 40, 88);
    uint16_t c_sheen  = stopping ? MSC_RGB565(192, 92, 52) : MSC_RGB565(64, 112, 196);

    // Subtle soft drop shadow (only when idle)
    if (!stopping)
        fb_draw_pill_shadow(fb, fw, fh, bx + 1, by + 2, hw, hh, 150);

    // Smooth rounded gradient pill
    fb_draw_pill(fb, fw, fh, bx, by, hw, hh, c_border, c_top, c_bot, c_sheen);

    // Centered group: ONLY [B icon] + 6px + [Astro 8-bit label]
    const char *label = stopping ? "Éjection..." : "Éjecter et retour";
    int text_w = TEXT_RECT(label, 0).width;
    const int gap = 6;
    int group_w = ui_btn_b.w + gap + text_w;
    int gx = bx + (hw - group_w) / 2;
    if (gx < bx + 8) gx = bx + 8;

    fb_blit_btn_icon(fb, fw, fh, &ui_btn_b, gx, by + (hh - ui_btn_b.h) / 2);
    gx += ui_btn_b.w + gap;

    rg_gui_draw_text(gx, by + 8, text_w + 4, label, MSC_C_WHITE, C_TRANSPARENT, RG_TEXT_NO_PADDING);
}

static void draw_msc_progress_bar(uint16_t *fb, int fw, int fh, int bar_x, int bar_y, int bar_w, int bar_h,
                                  bool mounted, bool disk_busy, int tick, bool stopping)
{
    const uint16_t c_track  = MSC_RGB565(6, 10, 24);
    const uint16_t c_border = stopping ? MSC_C_GOLD : MSC_RGB565(56, 92, 152);
    const uint16_t c_shadow = MSC_RGB565(4, 6, 16);

    // Outer smooth rounded pill track
    fb_draw_pill(fb, fw, fh, bar_x, bar_y, bar_w, bar_h, c_border, c_track, c_track, c_shadow);

    const int ix = bar_x + 2;
    const int iy = bar_y + 2;
    const int iw = bar_w - 4;
    const int ih = bar_h - 4; // 8 px tall
    if (iw <= 4 || ih <= 2)
        return;

    // Precompute smooth animation center in [0, iw - 1]
    int span = iw + 36;
    int sweep_x = (tick * 9) % span - 18;
    int calm_sweep_x = (tick * 6) % span - 18;
    int ping_period = (iw - 1) * 2;
    int ping_pos = (tick * 7) % (ping_period > 0 ? ping_period : 1);
    int bounce_x = (ping_pos < iw) ? ping_pos : (ping_period - ping_pos);

    for (int ry = 0; ry < ih; ++ry)
    {
        int py = iy + ry;
        if ((unsigned)py >= (unsigned)fh)
            continue;
        int inset = (ry == 0 || ry == ih - 1) ? 1 : 0;
        uint8_t sheen = (ry == 0) ? 72 : ((ry == 1) ? 36 : 0);
        uint16_t *row = fb + py * fw;

        for (int rx = inset; rx < iw - inset; ++rx)
        {
            int px = ix + rx;
            if ((unsigned)px >= (unsigned)fw)
                continue;

            uint16_t col = c_track;
            if (stopping)
            {
                uint8_t vt = (ih > 1) ? (uint8_t)((ry * 255) / (ih - 1)) : 0;
                col = fb_blend565(MSC_RGB565(220, 84, 38), MSC_RGB565(156, 48, 22), vt);
            }
            else if (!mounted)
            {
                // Connecting: keep bouncing comet alive even during initial FAT scan reads!
                int half_w = (iw * 17) / 100;
                if (half_w < 16) half_w = 16;
                int dist = rx - bounce_x;
                if (dist < 0) dist = -dist;
                if (dist < half_w)
                {
                    int k = half_w - dist;
                    uint8_t g = (uint8_t)((k * k * 255) / (half_w * half_w));
                    uint16_t glow = (dist < half_w / 3) ? MSC_RGB565(168, 240, 255) : MSC_C_CYAN;
                    col = fb_blend565(c_track, glow, g);
                }
            }
            else if (disk_busy)
            {
                // Active transfer: high-contrast gold-white energy wave over deep navy-blue base
                uint8_t vt = (ih > 1) ? (uint8_t)((ry * 255) / (ih - 1)) : 0;
                uint16_t base = fb_blend565(MSC_RGB565(18, 56, 108), MSC_RGB565(10, 32, 68), vt);
                int dist = rx - sweep_x;
                if (dist < 0) dist = -dist;
                if (dist < 36)
                {
                    uint8_t g = (uint8_t)(((36 - dist) * (36 - dist) * 255) / (36 * 36));
                    uint16_t glow = (dist < 12) ? MSC_RGB565(255, 246, 190) : MSC_C_GOLD;
                    col = fb_blend565(base, glow, g);
                }
                else
                {
                    col = base;
                }
            }
            else
            {
                // Mounted idle: calm glowing cyan-teal filled bar with gentle specular pulse
                uint8_t vt = (ih > 1) ? (uint8_t)((ry * 255) / (ih - 1)) : 0;
                uint16_t base = fb_blend565(MSC_RGB565(34, 136, 192), MSC_RGB565(20, 84, 136), vt);
                int dist = rx - calm_sweep_x;
                if (dist < 0) dist = -dist;
                if (dist < 36)
                {
                    uint8_t g = (uint8_t)(((36 - dist) * 180) / 36);
                    col = fb_blend565(base, MSC_RGB565(120, 224, 255), g);
                }
                else
                {
                    col = base;
                }
            }

            if (sheen > 0 && col != c_track)
                col = fb_blend565(col, MSC_C_WHITE, sheen);
            row[px] = col;
        }
    }
}

static void draw_msc_static_scene(uint16_t *fb, int fw, int fh, int px, int py, int pw, int ph)
{
    // Deep space background + stars
    fb_fill_rect(fb, fw, fh, 0, 0, fw, fh, MSC_C_SPACE);
    fb_draw_stars(fb, fw, fh, 0);

    // Mini Saturn & Moon sprites from boot animation
    boot_anim_blit_saturn_le(fb, fw, fh, 10, 8, 180);
    boot_anim_blit_moon_le(fb, fw, fh, fw - 44, 6, 175);

    // Astro-Go logo centered near top
    boot_anim_blit_logo_le(fb, fw, fh, (fw - 136) / 2, 6, true);

    // Central smooth-rounded cosmic panel + crisp static 64x48 USB trident logo
    fb_draw_pill_shadow(fb, fw, fh, px + 2, py + 3, pw, ph, 160);
    fb_draw_cosmic_panel(fb, fw, fh, px, py, pw, ph, MSC_RGB565(76, 126, 204));
    fb_blit_icon_scaled(fb, fw, fh, &ui_icon_usb_logo, (fw - 64) / 2, py + 9, 2);
}

static void draw_msc_dynamic_region(uint16_t *fb, int fw, int fh, int px, int py, int pw,
                                    double cap_gb, bool mounted, bool disk_busy, int tick, int dot_phase, bool stopping)
{
    const int dx = px + 8;
    const int dy = py + 62;
    const int dw = pw - 16;
    const int dh = 104;

    // Clear ONLY the dynamic inner region matching panel vertical gradient
    for (int ry = dy; ry < dy + dh; ++ry)
    {
        int pdy = ry - py;
        uint8_t grad_t = (172 > 1) ? (uint8_t)((pdy * 255) / 171) : 0;
        uint16_t row_col = fb_blend565(MSC_C_PANEL, MSC_RGB565(10, 16, 36), grad_t);
        uint16_t *row = fb + ry * fw;
        for (int rx = dx; rx < dx + dw; ++rx)
            row[rx] = row_col;
    }

    rg_surface_t surf = {
        .width = fw,
        .height = fh,
        .stride = fw * 2,
        .format = RG_PIXEL_565_LE,
        .data = fb,
    };
    rg_gui_set_surface(&surf);

    // Header
    rg_gui_draw_text(dx, py + 62, dw, "Mode Clé USB", MSC_C_WHITE, C_TRANSPARENT, RG_TEXT_ALIGN_CENTER | RG_TEXT_NO_PADDING);

    // Connection status
    if (stopping)
    {
        rg_gui_draw_text(dx, py + 76, dw, "Arrêt USB...", MSC_C_MARS, C_TRANSPARENT, RG_TEXT_ALIGN_CENTER | RG_TEXT_NO_PADDING);
    }
    else if (mounted)
    {
        rg_gui_draw_text(dx, py + 76, dw, "Connecté au PC", MSC_C_CYAN, C_TRANSPARENT, RG_TEXT_ALIGN_CENTER | RG_TEXT_NO_PADDING);
    }
    else
    {
        const char *dots[] = {"Connexion au PC", "Connexion au PC.", "Connexion au PC..", "Connexion au PC..."};
        rg_gui_draw_text(dx, py + 76, dw, dots[dot_phase & 3], MSC_C_MARS, C_TRANSPARENT, RG_TEXT_ALIGN_CENTER | RG_TEXT_NO_PADDING);
    }

    // SD capacity line
    char cap_str[36];
    if (cap_gb >= 1.0)
        snprintf(cap_str, sizeof(cap_str), "SD : %.1f Go (FAT32)", cap_gb);
    else if (cap_gb > 0.0)
        snprintf(cap_str, sizeof(cap_str), "SD : %.0f Mo (FAT32)", cap_gb * 1024.0);
    else
        snprintf(cap_str, sizeof(cap_str), "SD : prête");
    rg_gui_draw_text(dx, py + 90, dw, cap_str, MSC_C_SILVER, C_TRANSPARENT, RG_TEXT_ALIGN_CENTER | RG_TEXT_NO_PADDING);

    // Upgraded smooth glowing progress / activity bar
    int bar_w = pw - 44;
    int bar_h = 12;
    int bar_x = (fw - bar_w) / 2;
    int bar_y = py + 105;
    draw_msc_progress_bar(fb, fw, fh, bar_x, bar_y, bar_w, bar_h, mounted, disk_busy, tick, stopping);

    // Safety / status line (ASCII/Latin-1 only — no em-dash missing from Astro8bit)
    if (disk_busy)
        rg_gui_draw_text(dx, py + 121, dw, "Ne pas débrancher", MSC_C_RED, C_TRANSPARENT, RG_TEXT_ALIGN_CENTER | RG_TEXT_NO_PADDING);
    else
        rg_gui_draw_text(dx, py + 121, dw, "Éjectez sur le PC avant retour", MSC_C_DIM, C_TRANSPARENT, RG_TEXT_ALIGN_CENTER | RG_TEXT_NO_PADDING);

    // Smooth rounded Astro-Go eject pill button
    draw_eject_button(fb, fw, fh, px + 18, py + 137, pw - 36, 26, stopping);

    rg_gui_set_surface(NULL);
}

#endif // ASTRO_USB_MSC_SUPPORTED

bool usb_msc_run_session(void)
{
#if !ASTRO_USB_MSC_SUPPORTED
    rg_gui_alert("USB MSC", "Non disponible sur cette cible.");
    return false;
#else
    if (!rg_storage_ready())
    {
        rg_gui_alert("USB MSC", "Carte SD non detectee.");
        return false;
    }

    int fw = rg_display_get_width();
    int fh = rg_display_get_height();
    uint16_t *fb = rg_alloc((size_t)fw * fh * sizeof(uint16_t), MEM_SLOW);
    if (!fb)
    {
        rg_gui_alert("USB MSC", "Memoire insuffisante.");
        return false;
    }

    bool was_muted = rg_audio_get_mute();
    rg_audio_set_mute(true);
    ble_companion_set_sd_locked(true);
#ifdef RG_ENABLE_NETWORKING
    webui_stop();
#endif

    // Show transitioning message before tearing down SD
    fb_fill_rect(fb, fw, fh, 0, 0, fw, fh, MSC_C_SPACE);
    fb_draw_pill_shadow(fb, fw, fh, (fw - 224) / 2 + 2, (fh - 78) / 2 + 3, 224, 78, 160);
    fb_draw_cosmic_panel(fb, fw, fh, (fw - 224) / 2, (fh - 78) / 2, 224, 78, MSC_RGB565(76, 126, 204));
    {
        rg_surface_t surf = {
            .width = fw,
            .height = fh,
            .stride = fw * 2,
            .format = RG_PIXEL_565_LE,
            .data = fb,
        };
        rg_gui_set_surface(&surf);
        rg_gui_draw_text(0, fh / 2 - 14, fw, "Préparation USB...", MSC_C_WHITE, C_TRANSPARENT, RG_TEXT_ALIGN_CENTER | RG_TEXT_NO_PADDING);
        rg_gui_draw_text(0, fh / 2 + 4, fw, "Démontage carte SD", MSC_C_SILVER, C_TRANSPARENT, RG_TEXT_ALIGN_CENTER | RG_TEXT_NO_PADDING);
        rg_gui_set_surface(NULL);
    }
    rg_display_write_rect(0, 0, fw, fh, fw * 2, fb, 0);

    // Acquire raw SD card handle (FatFs is unmounted inside)
    sdmmc_card_t *raw_card = (sdmmc_card_t *)rg_storage_acquire_raw_sd();
    if (!raw_card)
    {
        free(fb);
        ble_companion_set_sd_locked(false);
#ifdef RG_ENABLE_NETWORKING
        if (rg_settings_get_number("launcher", "HTTPFileServer", 0))
            webui_start();
#endif
        rg_audio_set_mute(was_muted);
        rg_gui_alert("USB MSC", "Impossible d'acceder a la carte SD.");
        gui_invalidate();
        return true;
    }

    double cap_gb = ((double)raw_card->csd.capacity * raw_card->csd.sector_size) / (1024.0 * 1024.0 * 1024.0);

    // Release previously restored Serial/JTAG PHY handle if re-entering MSC mode
    if (s_usj_phy != NULL)
    {
        usb_del_phy(s_usj_phy);
        s_usj_phy = NULL;
    }

    // Register raw SD card directly for synchronous TinyUSB MSC callbacks
    s_msc_card = raw_card;
    s_msc_ejected = false;
    s_msc_mounted = false;
    s_msc_last_io_us = 0;

    // Use programmed NVS device serial for USB descriptor when present
    const char *dev_serial = rg_system_get_serial();
    if (dev_serial && dev_serial[0] != '\0')
    {
        snprintf(s_usb_serial, sizeof(s_usb_serial), "%s", dev_serial);
        s_string_desc_arr[3] = s_usb_serial;
    }

    const tinyusb_config_t tusb_cfg = {
        .device_descriptor = &s_device_desc,
        .string_descriptor = s_string_desc_arr,
        .string_descriptor_count = sizeof(s_string_desc_arr) / sizeof(s_string_desc_arr[0]),
        .external_phy = false,
        .configuration_descriptor = s_msc_fs_cfg_desc,
    };
    esp_err_t err = tinyusb_driver_install(&tusb_cfg);
    if (err != ESP_OK)
    {
        RG_LOGE("tinyusb_driver_install failed: 0x%x", err);
        s_msc_card = NULL;
        rg_storage_release_raw_sd(raw_card);
        free(fb);
        ble_companion_set_sd_locked(false);
#ifdef RG_ENABLE_NETWORKING
        if (rg_settings_get_number("launcher", "HTTPFileServer", 0))
            webui_start();
#endif
        rg_audio_set_mute(was_muted);
        rg_gui_alert("USB MSC", "Erreur pilote TinyUSB.");
        gui_invalidate();
        return true;
    }

    // Crisp 250ms disconnect/reconnect pulse so Windows drops COM8 cleanly on the first PnP attempt
    tud_disconnect();
    rg_task_delay(250);
    tud_connect();

    rg_system_set_usb_msc_active(true);
    rg_haptic_play_effect(RG_HAPTIC_EFFECT_DOUBLE_CLICK);

    const int pw = (fw >= 300) ? 276 : (fw - 16);
    const int ph = 172;
    const int px = (fw - pw) / 2;
    const int py = 46;
    const int dx = px + 8;
    const int dy = py + 62;
    const int dw = pw - 16;
    const int dh = 104;

    const int bar_w = pw - 44;
    const int bar_h = 12;
    const int bar_x = (fw - bar_w) / 2;
    const int bar_y = py + 105;

    // Draw full static scene ONCE to eliminate SPI/DMA contention during USB enumeration & transfer
    draw_msc_static_scene(fb, fw, fh, px, py, pw, ph);
    draw_msc_dynamic_region(fb, fw, fh, px, py, pw, cap_gb, tud_mounted(), false, 0, 0, false);
    rg_display_write_rect(0, 0, fw, fh, fw * 2, fb, 0);

    int tick = 0;
    int prev_dot_phase = 0;
    bool prev_mounted = tud_mounted();
    bool prev_busy = false;
    bool prev_ejected = s_msc_ejected;
    int64_t next_bar_draw = rg_system_timer() + 70000;
    while (true)
    {
        int64_t now = rg_system_timer();
        bool mounted = s_msc_mounted || tud_mounted();
        bool ejected = s_msc_ejected;
        int64_t last_io = s_msc_last_io_us;
        bool disk_busy = (last_io > 0 && (now - last_io) < 600000);
        int dot_phase = (tick / 5) & 3;

        ble_companion_process_ui_requests();

        bool state_changed = (mounted != prev_mounted) || (disk_busy != prev_busy) || (ejected != prev_ejected);
        bool dots_changed = (!mounted && dot_phase != prev_dot_phase);
        if (state_changed || dots_changed)
        {
            prev_mounted = mounted;
            prev_busy = disk_busy;
            prev_ejected = ejected;
            prev_dot_phase = dot_phase;
            draw_msc_dynamic_region(fb, fw, fh, px, py, pw, cap_gb, mounted && !ejected, disk_busy, tick, dot_phase, false);
            rg_display_write_rect(dx, dy, dw, dh, fw * 2, fb + dy * fw + dx, 0);
            next_bar_draw = now + (disk_busy ? 110000 : 70000);
        }
        else if (now >= next_bar_draw)
        {
            // Fast partial SPI blit of ONLY the 232x12 progress bar (~5.5 KB, ~1.1 ms)
            // Keeps the bar visibly alive in ALL states without affecting SD SPI2 transfers
            tick++;
            draw_msc_progress_bar(fb, fw, fh, bar_x, bar_y, bar_w, bar_h, mounted && !ejected, disk_busy, tick, false);
            rg_display_write_rect(bar_x, bar_y, bar_w, bar_h, fw * 2, fb + bar_y * fw + bar_x, 0);
            next_bar_draw = now + (disk_busy ? 110000 : 70000);
        }
        rg_system_tick(0);

        uint32_t keys = rg_input_read_gamepad();
        if (keys & RG_KEY_B)
        {
            rg_haptic_button_click();
            draw_msc_dynamic_region(fb, fw, fh, px, py, pw, cap_gb, mounted, disk_busy, tick, dot_phase, true);
            rg_display_write_rect(dx, dy, dw, dh, fw * 2, fb + dy * fw + dx, 0);

            // Wait briefly for any active sector transfer to settle
            int64_t wait_start = rg_system_timer();
            while (s_msc_last_io_us > 0 && (rg_system_timer() - s_msc_last_io_us) < 250000 &&
                   (rg_system_timer() - wait_start) < 800000)
            {
                rg_task_delay(20);
            }
            rg_input_wait_for_key(RG_KEY_B, false, 1000);
            break;
        }
        rg_task_delay(40);
    }

    // Disconnect cleanly before tearing down TinyUSB MSC stack
    s_msc_ejected = true;
    tud_disconnect();
    rg_task_delay(120);
    rg_system_set_usb_msc_active(false);
    esp_err_t uninst_err = tinyusb_driver_uninstall();
    s_msc_card = NULL;

    // Restore internal USB PHY to USB_SERIAL_JTAG so COM8 comes right back
    if (uninst_err == ESP_OK)
    {
        const usb_phy_config_t usj_cfg = {
            .controller = USB_PHY_CTRL_SERIAL_JTAG,
            .target = USB_PHY_TARGET_INT,
        };
        if (usb_new_phy(&usj_cfg, &s_usj_phy) != ESP_OK)
        {
            RG_LOGW("Failed to restore USB_SERIAL_JTAG PHY");
            s_usj_phy = NULL;
        }
    }

    // Release raw SD card and remount FatFs at /sd
    rg_storage_release_raw_sd(raw_card);
    free(fb);

    // If TinyUSB could not cleanly uninstall, restart safely so hardware never hangs
    if (uninst_err != ESP_OK)
    {
        RG_LOGE("tinyusb_driver_uninstall failed (0x%x), restarting...", uninst_err);
        rg_system_restart();
    }

    ble_companion_set_sd_locked(false);
#ifdef RG_ENABLE_NETWORKING
    if (rg_settings_get_number("launcher", "HTTPFileServer", 0))
        webui_start();
#endif
    rg_audio_set_mute(was_muted);
    gui_invalidate();
    return true;
#endif // ASTRO_USB_MSC_SUPPORTED
}

bool usb_msc_prompt_and_run(void)
{
    if (!gui.surface || !gui.surface->data)
        return false;

    int fw = gui.width;
    int fh = gui.height;
    uint16_t *fb = gui.surface->data;

    rg_haptic_play_effect(RG_HAPTIC_EFFECT_TICK_MEDIUM);

    // Draw simplified rounded popup directly over the live launcher framebuffer
    draw_popup_overlay(fb, fw, fh);
    rg_display_sync(true);
    rg_display_submit(gui.surface, 0);

    uint32_t prev_keys = rg_input_read_gamepad();
    bool enter_msc = false;

    while (true)
    {
        ble_companion_process_ui_requests();
        uint32_t ble_key = ble_companion_consume_keys();

        // Close automatically if USB data cable is unplugged while popup is shown
        if (!rg_system_usb_data_connected())
        {
            enter_msc = false;
            break;
        }
        rg_system_tick(0);

        uint32_t keys = rg_input_read_gamepad();
        uint32_t pressed = (keys & ~prev_keys) | (ble_key & ~(RG_KEY_VOL_UP | RG_KEY_VOL_DOWN));
        prev_keys = keys;

        if (pressed & RG_KEY_B)
        {
            rg_haptic_button_click();
            enter_msc = false;
            break;
        }
        else if (pressed & RG_KEY_A)
        {
            rg_haptic_button_click();
            enter_msc = true;
            break;
        }

        rg_task_delay(30);
    }

    if (enter_msc)
        return usb_msc_run_session();

    return false;
}
