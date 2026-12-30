#include <rg_system.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>

#include "applications.h"
#include "bitmaps/ui_buttons.h"
#include "ble_companion.h"
#include "boot_anim.h"
#include "console_logos.h"
#include "gui.h"
#include "ui_assets.h"

// Exact RGB565-LE helper for Astro-Go Cosmic / Mars theme
#define ASTRO_RGB565(r, g, b) ((rg_color_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
#define ASTRO_C_SPACE_BG      ASTRO_RGB565(8, 12, 28)    // #080C1C
#define ASTRO_C_PANEL_BG      ASTRO_RGB565(14, 22, 48)   // #0E1630
#define ASTRO_C_SEL_BG        ASTRO_RGB565(29, 51, 102)  // #1D3366
#define ASTRO_C_CARD_BORDER   ASTRO_RGB565(43, 62, 106)  // #2B3E6A
#define ASTRO_C_FOOTER_BG     ASTRO_RGB565(10, 16, 36)   // #0A1024
#define ASTRO_C_GOLD          ASTRO_RGB565(252, 224, 76) // #FCE04C
#define ASTRO_C_MARS          ASTRO_RGB565(232, 100, 40) // #E86428
#define ASTRO_C_CYAN          ASTRO_RGB565(72, 196, 248) // #48C4F8
#define ASTRO_C_WHITE         ASTRO_RGB565(248, 244, 236)// #F8F4EC
#define ASTRO_C_SILVER        ASTRO_RGB565(164, 184, 220)// #A4B8DC
#define ASTRO_C_SLATE         ASTRO_RGB565(72, 88, 120)  // #485878

#define HEADER_HEIGHT       (50)
#define FOOTER_HEIGHT       (18)
#define LOGO_WIDTH          (46)
#define PREVIEW_HEIGHT      ((int)(gui.height * 0.65f))
#define PREVIEW_WIDTH       ((int)(gui.width * 0.50f))

retro_gui_t gui;

#define SETTING_SELECTED_TAB    "SelectedTab"
#define SETTING_START_SCREEN    "StartScreen"
#define SETTING_STARTUP_MODE    "StartupMode"
#define SETTING_LANGUAGE        "Language"
#define SETTING_COLOR_THEME     "ColorTheme"
#define SETTING_SHOW_PREVIEW      "ShowPreview"
#define SETTING_SCROLL_MODE       "ScrollMode"
#define SETTING_HIDE_EMPTY_HOME   "HideEmptyHome"
#define SETTING_HIDE_EMPTY_LISTS  "HideEmptyLists"
#define SETTING_HIDE_TAB(name)    strcat((char[99]){"HideTab."}, (name))

static inline bool is_astro_theme(void)
{
    return (gui.color_theme % RG_COUNT(gui.themes)) != 3;
}

const char *gui_get_theme_label(int index)
{
    static const char *labels[4] = {"Astro Mars", "Deep Space", "Solar Flare", "Classic"};
    int i = index % 4;
    if (i < 0)
        i += 4;
    return labels[i];
}

static int max_visible_lines(const tab_t *tab, int *_line_height)
{
    int line_height = TEXT_RECT("ABC123", 0).height;
    int foot = is_astro_theme() ? FOOTER_HEIGHT : 0;
    if (_line_height) *_line_height = line_height;
    return (gui.height - (HEADER_HEIGHT + 6) - foot - (tab->navpath ? line_height : 0)) / line_height;
}

static void gui_reload_settings_fields(void)
{
    gui.selected_tab     = rg_settings_get_number(NS_APP, SETTING_SELECTED_TAB, gui.selected_tab);
    gui.startup_mode     = rg_settings_get_number(NS_APP, SETTING_STARTUP_MODE, gui.startup_mode);
    gui.language         = rg_settings_get_number(NS_APP, SETTING_LANGUAGE, gui.language);
    gui.color_theme      = rg_settings_get_number(NS_APP, SETTING_COLOR_THEME, gui.color_theme);
    gui.start_screen     = rg_settings_get_number(NS_APP, SETTING_START_SCREEN, gui.start_screen);
    gui.show_preview     = rg_settings_get_number(NS_APP, SETTING_SHOW_PREVIEW, gui.show_preview);
    gui.scroll_mode      = rg_settings_get_number(NS_APP, SETTING_SCROLL_MODE, gui.scroll_mode);
    gui.hide_empty_home  = rg_settings_get_boolean(NS_APP, SETTING_HIDE_EMPTY_HOME, gui.hide_empty_home);
    gui.hide_empty_lists = rg_settings_get_boolean(NS_APP, SETTING_HIDE_EMPTY_LISTS, gui.hide_empty_lists);
    gui.theme = &gui.themes[gui.color_theme % RG_COUNT(gui.themes)];
    for (size_t i = 0; i < gui.tabs_count; ++i)
        gui.tabs[i]->enabled = !rg_settings_get_number(NS_APP, SETTING_HIDE_TAB(gui.tabs[i]->name), 0);
}

void gui_init(bool cold_boot)
{
    gui = (retro_gui_t){
        .selected_tab     = rg_settings_get_number(NS_APP, SETTING_SELECTED_TAB, 0),
        .startup_mode     = rg_settings_get_number(NS_APP, SETTING_STARTUP_MODE, 0),
        .language         = rg_settings_get_number(NS_APP, SETTING_LANGUAGE, 0),
        .color_theme      = rg_settings_get_number(NS_APP, SETTING_COLOR_THEME, 0),
        .start_screen     = rg_settings_get_number(NS_APP, SETTING_START_SCREEN, START_SCREEN_AUTO),
        .show_preview     = rg_settings_get_number(NS_APP, SETTING_SHOW_PREVIEW, PREVIEW_MODE_COVER_SAVE),
        .scroll_mode      = rg_settings_get_number(NS_APP, SETTING_SCROLL_MODE, SCROLL_MODE_CENTER),
        .hide_empty_home  = rg_settings_get_boolean(NS_APP, SETTING_HIDE_EMPTY_HOME, false),
        .hide_empty_lists = rg_settings_get_boolean(NS_APP, SETTING_HIDE_EMPTY_LISTS, true),
        .width            = rg_display_get_width(),
        .height           = rg_display_get_height(),
    };
    // Auto: Show carousel on cold boot, browser on warm boot (after cleanly exiting an emulator)
    gui.browse = gui.start_screen == START_SCREEN_BROWSER || (gui.start_screen == START_SCREEN_AUTO && !cold_boot);
    gui.theme = &gui.themes[gui.color_theme % RG_COUNT(gui.themes)];
    gui.http_lock = false;
    gui.low_memory_mode = rg_system_get_app()->lowMemoryMode;
    gui.surface = rg_surface_create(gui.width, gui.height, RG_PIXEL_565_LE, MEM_SLOW);
    gui_update_theme();
}

void gui_event(gui_event_t event, tab_t *tab)
{
    if (tab && tab->event_handler)
        (*tab->event_handler)(event, tab);
}

tab_t *gui_add_tab(const char *name, const char *desc, void *arg, void *event_handler)
{
    RG_ASSERT_ARG(name && desc);

    tab_t *tab = calloc(1, sizeof(tab_t));

    snprintf(tab->name, sizeof(tab->name), "%s", name);
    snprintf(tab->desc, sizeof(tab->desc), "%s", desc);
    sprintf(tab->status[1].left, "Loading...");

    tab->event_handler = event_handler;
    tab->initialized = false;
    tab->enabled = !rg_settings_get_number(NS_APP, SETTING_HIDE_TAB(name), 0);
    tab->arg = arg;
    tab->listbox = (listbox_t){
        .items = calloc(10, sizeof(listbox_item_t)),
        .capacity = 10,
        .length = 0,
        .cursor = 0,
        .sort_mode = SORT_TEXT_ASC,
    };

    gui.tabs[gui.tabs_count++] = tab;

    RG_LOGI("Tab '%s' added at index %d\n", tab->name, gui.tabs_count - 1);

    return tab;
}

void gui_init_tab(tab_t *tab)
{
    if (!tab || tab->initialized)
        return;

    tab->initialized = true;
    // tab->status[0] = 0;

    gui_event(TAB_INIT, tab);
    gui_scroll_list(tab, SCROLL_SET, tab->listbox.cursor);
}

void gui_deinit_tab(tab_t *tab)
{
    if (!tab || !tab->initialized)
        return;

    // FIXME: Maybe the other images should be freed too?
    gui_event(TAB_DEINIT, tab);
    gui_set_preview(tab, NULL);
    gui_resize_list(tab, 10);

    tab->initialized = false;
}

tab_t *gui_get_tab(int index)
{
    return (index >= 0 && index < gui.tabs_count) ? gui.tabs[index] : NULL;
}

void gui_invalidate(void)
{
    gui_search_clear(NULL);
    gui_clear_cover_cache();
    if (rg_storage_ready())
    {
        rg_settings_reload();
        rg_gui_set_show_battery_pct(rg_settings_get_boolean(NS_GLOBAL, "BatteryPct", rg_gui_get_show_battery_pct()));
        rg_haptic_reload_settings();
        gui_reload_settings_fields();
        gui_update_theme();
    }
    for (size_t i = 0; i < gui.tabs_count; ++i)
        gui_deinit_tab(gui.tabs[i]);
    applications_refresh_empty_flags();
    // Kick the user out of the tab and only re-init upon manual re-entry
    gui.browse = false;
    // gui_init_tab(gui_get_current_tab());
}

rg_image_t *gui_get_image(const char *type, const char *subtype)
{
    char name[64];

    if (gui.low_memory_mode)
        return NULL;

    if (subtype && *subtype)
        snprintf(name, sizeof(name), "%s_%s.png", type, subtype);
    else
        snprintf(name, sizeof(name), "%s.png", type);

    // Try to get image from theme
    rg_image_t *img = rg_gui_get_theme_image(name);
    if (img)
        return img;

    // Then fallback to built-in images
    for (const binfile_t **img = builtin_images; *img; img++)
    {
        if (strcmp((*img)->name, name) == 0)
            return rg_surface_load_image((*img)->data, (*img)->size, 0);
    }

    return NULL;
}

tab_t *gui_get_current_tab(void)
{
    tab_t *tab = gui_get_tab(gui.selected_tab);
    if (!tab)
        RG_LOGE("current tab is NULL!");
    return tab;
}

tab_t *gui_set_current_tab(int index)
{
    tab_t *prev_tab = gui_get_tab(gui.selected_tab);
    tab_t *curr_tab;

    index %= (int)gui.tabs_count;

    if (index < 0)
        index += gui.tabs_count;

    gui.selected_tab = index;

    curr_tab = gui_get_tab(gui.selected_tab);

    if (prev_tab && prev_tab != curr_tab)
    {
        // FIXME: We should recompress the images rather than fully free them, because if a custom theme is
        //        used then it means that we're constantly reloading from SD Card which is very slow...
        rg_surface_free(prev_tab->background), prev_tab->background = NULL;
        // rg_surface_free(prev_tab->banner), prev_tab->banner = NULL;
        // rg_surface_free(prev_tab->logo), prev_tab->logo = NULL;
    }

    return curr_tab;
}

bool gui_is_tab_visible_home(const tab_t *tab)
{
    return tab && tab->enabled && !(gui.hide_empty_home && tab->empty);
}

tab_t *gui_move_tab_grid(int delta_vis)
{
    int vis[32];
    int vis_count = 0;
    int cur_pos = 0;

    for (size_t i = 0; i < gui.tabs_count && vis_count < 32; ++i)
    {
        if (gui_is_tab_visible_home(gui.tabs[i]))
        {
            if ((int)i == gui.selected_tab)
                cur_pos = vis_count;
            vis[vis_count++] = (int)i;
        }
    }

    if (vis_count <= 0)
        return gui_get_current_tab();

    int next_pos = cur_pos;
    if (delta_vis == 1 || delta_vis == -1)
    {
        next_pos = (cur_pos + delta_vis + vis_count) % vis_count;
    }
    else
    {
        int target = cur_pos + delta_vis;
        if (target >= 0 && target < vis_count)
            next_pos = target;
        else if (delta_vis > 0)
            next_pos = vis_count - 1;
        else
            next_pos = 0;
    }

    return gui_set_current_tab(vis[next_pos]);
}

void gui_set_status(tab_t *tab, const char *left, const char *right)
{
    if (!tab)
        tab = gui_get_current_tab();
    if (tab && left)
        strcpy(tab->status[1].left, left);
    if (tab && right)
        strcpy(tab->status[1].right, right);
}

void gui_update_theme(void)
{
    // Load our four color schemes from gui theme (Astro Mars, Deep Space, Solar Flare, Classic)
    gui.themes[0].background = rg_gui_get_theme_color("launcher_1", "background", ASTRO_C_SPACE_BG);
    gui.themes[0].foreground = rg_gui_get_theme_color("launcher_1", "foreground", ASTRO_C_GOLD);
    gui.themes[0].list.standard_bg = rg_gui_get_theme_color("launcher_1", "list_standard_bg", C_TRANSPARENT);
    gui.themes[0].list.standard_fg = rg_gui_get_theme_color("launcher_1", "list_standard_fg", ASTRO_C_SILVER);
    gui.themes[0].list.selected_bg = rg_gui_get_theme_color("launcher_1", "list_selected_bg", ASTRO_C_SEL_BG);
    gui.themes[0].list.selected_fg = rg_gui_get_theme_color("launcher_1", "list_selected_fg", ASTRO_C_GOLD);

    gui.themes[1].background = rg_gui_get_theme_color("launcher_2", "background", ASTRO_RGB565(6, 10, 24));
    gui.themes[1].foreground = rg_gui_get_theme_color("launcher_2", "foreground", ASTRO_C_CYAN);
    gui.themes[1].list.standard_bg = rg_gui_get_theme_color("launcher_2", "list_standard_bg", C_TRANSPARENT);
    gui.themes[1].list.standard_fg = rg_gui_get_theme_color("launcher_2", "list_standard_fg", ASTRO_RGB565(154, 180, 216));
    gui.themes[1].list.selected_bg = rg_gui_get_theme_color("launcher_2", "list_selected_bg", ASTRO_RGB565(22, 44, 84));
    gui.themes[1].list.selected_fg = rg_gui_get_theme_color("launcher_2", "list_selected_fg", ASTRO_RGB565(168, 240, 255));

    gui.themes[2].background = rg_gui_get_theme_color("launcher_3", "background", ASTRO_RGB565(24, 16, 34));
    gui.themes[2].foreground = rg_gui_get_theme_color("launcher_3", "foreground", ASTRO_RGB565(252, 168, 64));
    gui.themes[2].list.standard_bg = rg_gui_get_theme_color("launcher_3", "list_standard_bg", C_TRANSPARENT);
    gui.themes[2].list.standard_fg = rg_gui_get_theme_color("launcher_3", "list_standard_fg", ASTRO_RGB565(192, 164, 176));
    gui.themes[2].list.selected_bg = rg_gui_get_theme_color("launcher_3", "list_selected_bg", ASTRO_RGB565(140, 50, 32));
    gui.themes[2].list.selected_fg = rg_gui_get_theme_color("launcher_3", "list_selected_fg", ASTRO_RGB565(255, 244, 220));

    gui.themes[3].background = rg_gui_get_theme_color("launcher_4", "background", C_BLACK);
    gui.themes[3].foreground = rg_gui_get_theme_color("launcher_4", "foreground", C_SNOW);
    gui.themes[3].list.standard_bg = rg_gui_get_theme_color("launcher_4", "list_standard_bg", C_TRANSPARENT);
    gui.themes[3].list.standard_fg = rg_gui_get_theme_color("launcher_4", "list_standard_fg", C_DARK_GRAY);
    gui.themes[3].list.selected_bg = rg_gui_get_theme_color("launcher_4", "list_selected_bg", C_WHITE);
    gui.themes[3].list.selected_fg = rg_gui_get_theme_color("launcher_4", "list_selected_fg", C_BLACK);

    // Flush our image cache to make sure the new images are loaded next time
    for (size_t i = 0; i < gui.tabs_count; ++i)
    {
        tab_t *tab = gui.tabs[i];
        rg_surface_free(tab->background), tab->background = NULL;
        rg_surface_free(tab->banner), tab->banner = NULL;
        rg_surface_free(tab->logo), tab->logo = NULL;
    }
}

void gui_save_config(void)
{
    rg_settings_set_number(NS_APP, SETTING_SELECTED_TAB, gui.selected_tab);
    rg_settings_set_number(NS_APP, SETTING_START_SCREEN, gui.start_screen);
    rg_settings_set_number(NS_APP, SETTING_SHOW_PREVIEW, gui.show_preview);
    rg_settings_set_number(NS_APP, SETTING_SCROLL_MODE, gui.scroll_mode);
    rg_settings_set_number(NS_APP, SETTING_COLOR_THEME, gui.color_theme);
    rg_settings_set_number(NS_APP, SETTING_STARTUP_MODE, gui.startup_mode);
    rg_settings_set_boolean(NS_APP, SETTING_HIDE_EMPTY_HOME, gui.hide_empty_home);
    rg_settings_set_boolean(NS_APP, SETTING_HIDE_EMPTY_LISTS, gui.hide_empty_lists);
    for (int i = 0; i < gui.tabs_count; i++)
        rg_settings_set_number(NS_APP, SETTING_HIDE_TAB(gui.tabs[i]->name), !gui.tabs[i]->enabled);
    rg_settings_commit();
}

static int *s_filter_idx = NULL;
static int s_filter_cap = 0;
static int s_filter_count = 0;
static int s_filter_cursor = 0;
static const tab_t *s_filter_tab = NULL;

static bool filter_is_active(const tab_t *tab);

listbox_item_t *gui_get_selected_item(tab_t *tab)
{
    if (tab && gui.browse)
    {
        if (filter_is_active(tab))
        {
            if (s_filter_count <= 0 || s_filter_cursor < 0 || s_filter_cursor >= s_filter_count)
                return NULL;
            int idx = s_filter_idx[s_filter_cursor];
            if (idx >= 0 && idx < tab->listbox.length)
                return &tab->listbox.items[idx];
            return NULL;
        }
        listbox_t *list = &tab->listbox;
        if (list->cursor >= 0 && list->cursor < list->length)
            return &list->items[list->cursor];
    }
    return NULL;
}

static int list_comp_text_asc(const listbox_item_t *a, const listbox_item_t *b)
{
    return a->group == b->group ? strcasecmp(a->text, b->text) : ((int)a->group - b->group);
}

static int list_comp_text_desc(const listbox_item_t *a, const listbox_item_t *b)
{
    return a->group == b->group ? strcasecmp(b->text, a->text) : ((int)a->group - b->group);
}

static int list_comp_id_asc(const listbox_item_t *a, const listbox_item_t *b)
{
    return a->group == b->group ? ((int)a->order - b->order) : ((int)a->group - b->group);
}

static int list_comp_id_desc(const listbox_item_t *a, const listbox_item_t *b)
{
    return a->group == b->group ? ((int)b->order - a->order) : ((int)a->group - b->group);
}

void gui_sort_list(tab_t *tab)
{
    void *comp[] = {&list_comp_id_asc, &list_comp_id_desc, &list_comp_text_asc, &list_comp_text_desc};
    size_t sort_mode = tab->listbox.sort_mode - 1;

    if (!tab->listbox.length || sort_mode > RG_COUNT(comp) - 1)
        return;

    qsort((void*)tab->listbox.items, tab->listbox.length, sizeof(listbox_item_t), comp[sort_mode]);
}

void gui_resize_list(tab_t *tab, int new_size)
{
    listbox_t *list = &tab->listbox;

    if (new_size == list->length)
        return;

    // Always grow but only shrink past a certain threshold
    if (new_size >= list->capacity || list->capacity - new_size >= 20)
    {
        list->capacity = new_size + 10;
        list->items = realloc(list->items, list->capacity * sizeof(listbox_item_t));
        RG_LOGI("Resized list '%s' from %d to %d items (new capacity: %d)\n",
            tab->name, list->length, new_size, list->capacity);
    }

    for (int i = list->length; i < list->capacity; i++)
        memset(&list->items[i], 0, sizeof(listbox_item_t));

    list->length = new_size;

    if (list->cursor >= new_size)
        list->cursor = new_size ? new_size - 1 : 0;
}

void gui_scroll_list(tab_t *tab, scroll_whence_t mode, int arg)
{
    listbox_t *list = &tab->listbox;
    int list_length = list->length;
    int old_cursor = list->cursor;
    int new_cursor = RG_MAX(RG_MIN(old_cursor, list_length - 1), 0);

    if (list_length == 0)
    {
        // new_cursor = -1;
        new_cursor = 0;
    }
    else if (mode == SCROLL_SET)
    {
        new_cursor = arg;
    }
    else if (mode == SCROLL_LINE)
    {
        new_cursor += arg;
        // In line mode we wrap around
        if (new_cursor > list_length - 1)
            new_cursor = 0;
        else if (new_cursor < 0)
            new_cursor = list_length - 1;
    }
    else if (mode == SCROLL_PAGE)
    {
        new_cursor += arg * max_visible_lines(tab, NULL);
        // In page mode we stop at the edges
        if (new_cursor > list_length - 1)
            new_cursor = list_length - 1;
        else if (new_cursor < 0)
            new_cursor = 0;
    }

    // Check for invalid cursor
    if (new_cursor < 0 || new_cursor > list_length - 1)
    {
        RG_LOGW("Invalid cursor position: %d, list length: %d", new_cursor, list_length);
        new_cursor = 0; // -1;
    }

    if (list_length > 0 && list->items[new_cursor].arg)
        sprintf(tab->status[0].left, "%d / %d", (new_cursor + 1) % 10000, list_length % 10000);
    else
        strcpy(tab->status[0].left, "List empty");

    // if (new_cursor != old_cursor)
    {
        list->cursor = new_cursor;
        gui_event(TAB_SCROLL, tab);
    }
}

static const ui_icon_t *find_ui_icon(const char *name)
{
    if (!name)
        return NULL;
    for (size_t i = 0; i < UI_ICONS_COUNT; ++i)
    {
        if (strcasecmp(ui_icons[i].name, name) == 0)
            return &ui_icons[i];
    }
    return NULL;
}

static void blit_ui_icon_scaled_le(uint16_t *fb, int fb_w, int fb_h, const ui_icon_t *icon, int dx, int dy, int scale)
{
    if (!fb || !icon || scale <= 0)
        return;
    for (int y = 0; y < icon->h; ++y)
    {
        const uint8_t *srow = icon->pixels + y * icon->w;
        for (int x = 0; x < icon->w; ++x)
        {
            uint8_t idx = srow[x];
            if (idx == 0 || idx > icon->palette_len)
                continue;
            uint16_t col = icon->palette_le[idx - 1];
            int bx = dx + x * scale;
            int by = dy + y * scale;
            for (int sy = 0; sy < scale; ++sy)
            {
                int py = by + sy;
                if ((unsigned)py >= (unsigned)fb_h)
                    continue;
                uint16_t *drow = fb + py * fb_w;
                for (int sx = 0; sx < scale; ++sx)
                {
                    int px = bx + sx;
                    if ((unsigned)px < (unsigned)fb_w)
                        drow[px] = col;
                }
            }
        }
    }
}

static inline uint16_t dim565_le_local(uint16_t c, int scale256)
{
    uint32_t r = ((c >> 11) & 0x1F) * (uint32_t)scale256 >> 8;
    uint32_t g = ((c >> 5) & 0x3F) * (uint32_t)scale256 >> 8;
    uint32_t b = (c & 0x1F) * (uint32_t)scale256 >> 8;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

static inline uint16_t blend565_le(uint16_t dst, uint16_t src, uint8_t alpha)
{
    if (alpha >= 255) return src;
    if (alpha == 0) return dst;
    uint32_t inv = 255 - alpha;
    uint32_t r = (((dst >> 11) & 0x1F) * inv + ((src >> 11) & 0x1F) * alpha) >> 8;
    uint32_t g = (((dst >> 5) & 0x3F) * inv + ((src >> 5) & 0x3F) * alpha) >> 8;
    uint32_t b = ((dst & 0x1F) * inv + (src & 0x1F) * alpha) >> 8;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

static void draw_soft_divider_le(uint16_t *fb, int fb_w, int fb_h, int x0, int x1, int y,
                                 uint16_t edge_col, uint16_t mid_col)
{
    if (!fb || (unsigned)y >= (unsigned)fb_h || x1 <= x0)
        return;
    int cx = (x0 + x1) / 2;
    int half = (x1 - x0) / 2;
    if (half < 1) half = 1;
    uint16_t *row = fb + y * fb_w;
    for (int x = x0; x <= x1; ++x)
    {
        if ((unsigned)x >= (unsigned)fb_w)
            continue;
        int dist = x > cx ? (x - cx) : (cx - x);
        uint8_t t = (uint8_t)(255 - (dist * 255) / half);
        row[x] = blend565_le(edge_col, mid_col, t);
    }
}

static void draw_rounded_rect_le(uint16_t *fb, int fb_w, int fb_h, int x, int y, int rw, int rh,
                                 uint16_t border_col, rg_color_t fill_col)
{
    if (!fb || rw < 4 || rh < 4)
        return;
    for (int dy = 0; dy < rh; ++dy)
    {
        int py = y + dy;
        if ((unsigned)py >= (unsigned)fb_h)
            continue;
        int inset = 0;
        if (dy == 0 || dy == rh - 1) inset = 2;
        else if (dy == 1 || dy == rh - 2) inset = 1;

        uint16_t *row = fb + py * fb_w;
        for (int dx = inset; dx < rw - inset; ++dx)
        {
            int px = x + dx;
            if ((unsigned)px >= (unsigned)fb_w)
                continue;
            bool is_edge = (dy == 0 || dy == rh - 1 || dx == inset || dx == rw - inset - 1);
            if (is_edge)
                row[px] = border_col;
            else if (fill_col != C_NONE)
                row[px] = (uint16_t)fill_col;
        }
    }
}

static const console_logo_t *find_console_logo(const char *name)
{
    if (!name)
        return NULL;
    // UI navigation tabs render as dynamic localized text from translations.h
    if (strcasecmp(name, "all") == 0 ||
        strcasecmp(name, "favorite") == 0 ||
        strcasecmp(name, "recent") == 0 ||
        strcasecmp(name, "settings") == 0)
        return NULL;
    for (int i = 0; i < CONSOLE_LOGOS_COUNT; ++i)
    {
        if (strcasecmp(console_logos[i].name, name) == 0)
            return &console_logos[i];
    }
    return NULL;
}

static const char *gui_get_tab_label(const tab_t *tab)
{
    if (!tab)
        return "";
    if (strcasecmp(tab->name, "all") == 0)      return _("All games");
    if (strcasecmp(tab->name, "favorite") == 0) return _("Favorites");
    if (strcasecmp(tab->name, "recent") == 0)   return _("Recent");
    if (strcasecmp(tab->name, "settings") == 0) return _("Settings");
    return tab->desc[0] ? tab->desc : tab->name;
}

static void blit_console_logo_alpha_le(uint16_t *fb, int fb_w, int fb_h, const console_logo_t *logo,
                                       int cx, int cy, int max_w, int max_h,
                                       uint16_t fg_col, uint8_t alpha, int clip_y0, int clip_y1)
{
    if (!fb || !logo || !logo->bits || logo->w == 0 || logo->h == 0 || alpha == 0)
        return;

    float sx_f = (float)max_w / (float)logo->w;
    float sy_f = (float)max_h / (float)logo->h;
    float scale = (sx_f < sy_f) ? sx_f : sy_f;
    if (scale > 2.2f)
        scale = 2.2f;

    int dw = (int)((float)logo->w * scale + 0.5f);
    int dh = (int)((float)logo->h * scale + 0.5f);
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;

    int ox = cx - dw / 2;
    int oy = cy - dh / 2;
    int stride = (logo->w + 7) >> 3;
    uint8_t sh_alpha = (alpha >= 80) ? (uint8_t)(alpha >> 1) : 0;

    for (int y = 0; y < dh; ++y)
    {
        int py = oy + y;
        if (py < clip_y0 || py >= clip_y1 || (unsigned)py >= (unsigned)fb_h)
            continue;
        int sy = (y * logo->h) / dh;
        const uint8_t *srow = logo->bits + sy * stride;
        uint16_t *drow = fb + py * fb_w;
        uint16_t *srow_dst = (sh_alpha > 0 && py + 1 < clip_y1 && (unsigned)(py + 1) < (unsigned)fb_h)
            ? (fb + (py + 1) * fb_w) : NULL;

        for (int x = 0; x < dw; ++x)
        {
            int px = ox + x;
            if ((unsigned)px >= (unsigned)fb_w)
                continue;
            int sx = (x * logo->w) / dw;
            if (srow[sx >> 3] & (0x80 >> (sx & 7)))
            {
                if (srow_dst && (unsigned)(px + 1) < (unsigned)fb_w)
                    srow_dst[px + 1] = blend565_le(srow_dst[px + 1], ASTRO_RGB565(4, 6, 16), sh_alpha);
                drow[px] = blend565_le(drow[px], fg_col, alpha);
            }
        }
    }
}

static void blit_console_logo_left_le(uint16_t *fb, int fb_w, int fb_h, const console_logo_t *logo,
                                      int left_x, int cy, int max_w, int max_h,
                                      uint16_t fg_col, uint8_t alpha, int clip_y0, int clip_y1)
{
    if (!fb || !logo || !logo->bits || logo->w == 0 || logo->h == 0 || alpha == 0)
        return;

    float sx_f = (float)max_w / (float)logo->w;
    float sy_f = (float)max_h / (float)logo->h;
    float scale = (sx_f < sy_f) ? sx_f : sy_f;
    if (scale > 2.0f)
        scale = 2.0f;

    int dw = (int)((float)logo->w * scale + 0.5f);
    if (dw < 1) dw = 1;
    blit_console_logo_alpha_le(fb, fb_w, fb_h, logo, left_x + dw / 2, cy, max_w, max_h, fg_col, alpha, clip_y0, clip_y1);
}

static void blit_localized_wordmark_le(uint16_t *fb, int fb_w, int fb_h, const char *text,
                                       int cx, int cy, int max_w, int max_h,
                                       uint16_t fg_col, uint8_t alpha, int clip_y0, int clip_y1,
                                       bool align_left)
{
    if (!fb || !text || !text[0] || alpha == 0)
        return;

    const int sw = 320;
    const int sh = 32;
    static uint16_t *s_wm_buf = NULL;
    static rg_surface_t s_wm_surf = {0};

    if (!s_wm_buf)
    {
        s_wm_buf = rg_alloc((size_t)sw * (size_t)sh * sizeof(uint16_t), MEM_SLOW);
        if (!s_wm_buf)
        {
            rg_color_t fg = blend565_le(ASTRO_C_SPACE_BG, fg_col, alpha);
            int tx = align_left ? cx : 16;
            int tw = align_left ? max_w : (fb_w - 32);
            rg_gui_draw_text(tx, cy - 5, tw, text, fg, C_TRANSPARENT, align_left ? 0 : RG_TEXT_ALIGN_CENTER);
            return;
        }
        s_wm_surf.width = sw;
        s_wm_surf.height = sh;
        s_wm_surf.stride = sw * sizeof(uint16_t);
        s_wm_surf.format = RG_PIXEL_565_LE;
        s_wm_surf.data = s_wm_buf;
    }

    memset(s_wm_buf, 0, (size_t)sw * (size_t)sh * sizeof(uint16_t));
    rg_gui_set_surface(&s_wm_surf);
    rg_gui_draw_text(0, 2, sw, text, C_WHITE, C_BLACK, RG_TEXT_NO_PADDING);
    rg_gui_set_surface(gui.surface);

    int min_x = sw, max_x = -1, min_y = sh, max_y = -1;
    for (int y = 0; y < sh; ++y)
    {
        const uint16_t *row = s_wm_buf + y * sw;
        for (int x = 0; x < sw; ++x)
        {
            if (row[x])
            {
                if (x < min_x) min_x = x;
                if (x > max_x) max_x = x;
                if (y < min_y) min_y = y;
                if (y > max_y) max_y = y;
            }
        }
    }

    if (max_x < min_x || max_y < min_y)
        return;

    int bw = max_x - min_x + 1;
    int bh = max_y - min_y + 1;
    float sx_f = (float)max_w / (float)bw;
    float sy_f = (float)max_h / (float)bh;
    float scale = (sx_f < sy_f) ? sx_f : sy_f;
    float max_scale = align_left ? 2.0f : 3.0f;
    if (scale > max_scale)
        scale = max_scale;

    int dw = (int)((float)bw * scale + 0.5f);
    int dh = (int)((float)bh * scale + 0.5f);
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;

    int ox = align_left ? cx : (cx - dw / 2);
    int oy = cy - dh / 2;
    uint8_t sh_alpha = (alpha >= 80) ? (uint8_t)(alpha >> 1) : 0;

    for (int y = 0; y < dh; ++y)
    {
        int py = oy + y;
        if (py < clip_y0 || py >= clip_y1 || (unsigned)py >= (unsigned)fb_h)
            continue;
        int sy = min_y + (y * bh) / dh;
        if ((unsigned)sy >= (unsigned)sh)
            continue;
        const uint16_t *src_row = s_wm_buf + sy * sw;
        uint16_t *drow = fb + py * fb_w;
        uint16_t *srow_dst = (sh_alpha > 0 && py + 1 < clip_y1 && (unsigned)(py + 1) < (unsigned)fb_h)
            ? (fb + (py + 1) * fb_w) : NULL;

        for (int x = 0; x < dw; ++x)
        {
            int px = ox + x;
            if ((unsigned)px >= (unsigned)fb_w)
                continue;
            int sx = min_x + (x * bw) / dw;
            if ((unsigned)sx < (unsigned)sw && src_row[sx])
            {
                if (srow_dst && (unsigned)(px + 1) < (unsigned)fb_w)
                    srow_dst[px + 1] = blend565_le(srow_dst[px + 1], ASTRO_RGB565(4, 6, 16), sh_alpha);
                drow[px] = blend565_le(drow[px], fg_col, alpha);
            }
        }
    }
}

static void blit_ui_icon_le(uint16_t *fb, int fb_w, int fb_h, const ui_icon_t *icon, int dx, int dy)
{
    blit_ui_icon_scaled_le(fb, fb_w, fb_h, icon, dx, dy, 1);
}

static const char *get_short_tab_label(const char *name, char *buf, size_t sz)
{
    if (!name) { buf[0] = 0; return buf; }
    if (strcasecmp(name, "all") == 0)      return _("ALL");
    if (strcasecmp(name, "favorite") == 0) return "FAV";
    if (strcasecmp(name, "recent") == 0)   return "REC";
    if (strcasecmp(name, "settings") == 0) return "PARAMS";
    if (strcasecmp(name, "gw") == 0)       return "G&W";
    if (strcasecmp(name, "lnx") == 0)      return "LYNX";
    size_t k = 0;
    for (; name[k] && k + 1 < sz && k < 5; ++k)
    {
        char ch = name[k];
        buf[k] = (ch >= 'a' && ch <= 'z') ? (char)(ch - 32) : ch;
    }
    buf[k] = 0;
    return buf;
}

static void draw_astro_backdrop(bool home_screen, bool moon_watermark)
{
    if (!gui.surface || !gui.surface->data)
        return;
    int scheme = gui.color_theme % RG_COUNT(gui.themes);
    int w = gui.width;
    int h = gui.height;
    uint16_t *dst = gui.surface->data;

    // 1. Astronomical sky gradient tailored to scheme
    for (int y = 0; y < h; ++y)
    {
        int r, g, b;
        if (scheme == 2) // Solar Flare (cosmic plum -> warm amber horizon)
        {
            r = (20 + (y * 42) / h) / (home_screen ? 1 : 2);
            g = (12 + (y * 16) / h) / (home_screen ? 1 : 2);
            b = (32 + (y * 10) / h) / (home_screen ? 1 : 2);
        }
        else if (scheme == 1) // Deep Space (midnight indigo)
        {
            r = (5 + (y * 6) / h) / (home_screen ? 1 : 2);
            g = (9 + (y * 12) / h) / (home_screen ? 1 : 2);
            b = (24 + (y * 30) / h) / (home_screen ? 1 : 2);
        }
        else // Astro Mars (deep space -> subtle Mars crimson twilight glow at bottom)
        {
            r = (8 + (y * 34) / h) / (home_screen ? 1 : 2);
            g = (10 + (y * 14) / h) / (home_screen ? 1 : 2);
            b = (28 + (y * 14) / h) / (home_screen ? 1 : 2);
            if (home_screen && y >= h - 38)
            {
                int k = y - (h - 38);
                r += (k * 36) / 38;
                g += (k * 10) / 38;
            }
        }
        if (r > 255) r = 255;
        if (g > 255) g = 255;
        if (b > 255) b = 255;
        rg_color_t row_col = ASTRO_RGB565(r, g, b);
        uint16_t *row = dst + y * w;
        for (int x = 0; x < w; ++x)
            row[x] = row_col;
    }

    // 2. Crisp deterministic pixel starfield
    uint32_t s = 0xA5720601u;
    int count = home_screen ? 68 : 30;
    rg_color_t c_dim  = ASTRO_RGB565(72, 92, 136);
    rg_color_t c_mid  = ASTRO_RGB565(152, 184, 228);
    rg_color_t c_hi   = ASTRO_RGB565(248, 244, 236);
    rg_color_t c_cyan = ASTRO_RGB565(96, 224, 255);
    for (int i = 0; i < count; ++i)
    {
        s = s * 1664525u + 1013904223u;
        int sx = (int)((s >> 16) % (uint32_t)w);
        s = s * 1664525u + 1013904223u;
        int sy = (int)((s >> 16) % (uint32_t)(home_screen ? (h - 28) : (h - FOOTER_HEIGHT - 2)));
        if (!home_screen && sy > HEADER_HEIGHT && (i & 1))
            continue;
        rg_color_t sc = (i % 11 == 0) ? c_cyan : ((i % 6 == 0) ? c_hi : ((i % 3 == 0) ? c_mid : c_dim));
        dst[sy * w + sx] = sc;
        if (home_screen && (i % 17 == 0) && sx > 1 && sx < w - 2 && sy > 1 && sy < h - 30)
        {
            dst[sy * w + sx - 1] = c_dim;
            dst[sy * w + sx + 1] = c_dim;
            dst[(sy - 1) * w + sx] = c_dim;
            dst[(sy + 1) * w + sx] = c_dim;
        }
    }

    // 3. Real Saturn & softly dimmed Moon sprites reused from boot_anim
    if (home_screen)
    {
        boot_anim_blit_saturn_le(dst, w, h, 16, 9, 230);
        boot_anim_blit_moon_le(dst, w, h, 274, 152, 90);

        // Rich Bayer-dithered dark Martian rocky horizon ridge + peeking green Martian!
        if (scheme == 0 || scheme == 2)
        {
            rg_color_t ridge_lit = (scheme == 0) ? ASTRO_RGB565(164, 64, 42) : ASTRO_RGB565(156, 70, 38);
            rg_color_t ridge_mid = (scheme == 0) ? ASTRO_RGB565(88, 30, 26)  : ASTRO_RGB565(82, 32, 32);
            rg_color_t ridge_col = (scheme == 0) ? ASTRO_RGB565(46, 18, 22)  : ASTRO_RGB565(46, 18, 26);
            for (int x = 0; x < w; ++x)
            {
                int ridge_y = 223;
                if (x < 36) ridge_y = 216 + (x % 7 == 0);
                else if (x < 70) ridge_y = 216 + ((x - 36) * 8) / 34;
                else if (x > 250 && x < 284) ridge_y = 224 - ((x - 250) * 8) / 34;
                else if (x >= 284) ridge_y = 216 + (x % 9 == 0);
                else ridge_y = 224 - ((x / 17) & 1);

                dst[ridge_y * w + x] = ridge_lit;
                for (int y = ridge_y + 1; y < h; ++y)
                {
                    int dy = y - ridge_y;
                    rg_color_t c = (dy < 3) ? ridge_mid : ((dy == 3 && ((x + y) & 1)) ? ridge_mid : ridge_col);
                    dst[y * w + x] = c;
                }
            }
            if (scheme == 0)
                boot_anim_blit_martian_le(dst, w, h, 296, 195, 1);
        }
    }
    else if (moon_watermark)
    {
        boot_anim_blit_moon_le(dst, w, h, 278, 178, 60);
    }
}

    // 24-entry PSRAM LRU Cover Cache shared across all tabs
#define COVER_CACHE_SIZE 24
typedef struct {
    uint32_t h1;
    uint32_t h2;
    uint32_t lru;
    rg_image_t *img;
    bool tried;
    bool valid;
} cover_cache_entry_t;

static cover_cache_entry_t s_cover_cache[COVER_CACHE_SIZE];
static uint32_t s_cover_lru_tick = 1;

static void cover_cache_key(const retro_file_t *file, uint32_t *h1, uint32_t *h2)
{
    const char *folder = (file && file->folder) ? file->folder : "";
    const char *name = (file && file->name) ? file->name : "";
    *h1 = rg_crc32(0, (const uint8_t *)folder, strlen(folder));
    *h2 = rg_crc32(0, (const uint8_t *)name, strlen(name));
}

void gui_clear_cover_cache(void)
{
    for (int i = 0; i < COVER_CACHE_SIZE; ++i)
    {
        if (s_cover_cache[i].img)
            rg_surface_free(s_cover_cache[i].img);
        memset(&s_cover_cache[i], 0, sizeof(s_cover_cache[i]));
    }
    s_cover_lru_tick = 1;
}

static cover_cache_entry_t *cover_cache_find(const retro_file_t *file)
{
    if (!file || file->type != RETRO_TYPE_FILE)
        return NULL;
    uint32_t h1, h2;
    cover_cache_key(file, &h1, &h2);
    for (int i = 0; i < COVER_CACHE_SIZE; ++i)
    {
        if (s_cover_cache[i].valid && s_cover_cache[i].h1 == h1 && s_cover_cache[i].h2 == h2)
        {
            s_cover_cache[i].lru = ++s_cover_lru_tick;
            return &s_cover_cache[i];
        }
    }
    return NULL;
}

static rg_image_t *cover_cache_get(const retro_file_t *file, bool *out_tried)
{
    cover_cache_entry_t *e = cover_cache_find(file);
    if (out_tried)
        *out_tried = (e != NULL && e->tried);
    return e ? e->img : NULL;
}

static void cover_cache_store(const retro_file_t *file, rg_image_t *img, bool tried)
{
    if (!file || file->type != RETRO_TYPE_FILE)
    {
        if (img) rg_surface_free(img);
        return;
    }
    uint32_t h1, h2;
    cover_cache_key(file, &h1, &h2);

    int slot = -1;
    uint32_t oldest = 0xFFFFFFFFu;
    for (int i = 0; i < COVER_CACHE_SIZE; ++i)
    {
        if (s_cover_cache[i].valid && s_cover_cache[i].h1 == h1 && s_cover_cache[i].h2 == h2)
        {
            slot = i;
            break;
        }
        if (!s_cover_cache[i].valid)
        {
            slot = i;
            break;
        }
        if (s_cover_cache[i].lru < oldest)
        {
            oldest = s_cover_cache[i].lru;
            slot = i;
        }
    }
    if (slot < 0)
        slot = 0;

    if (s_cover_cache[slot].img)
        rg_surface_free(s_cover_cache[slot].img);

    s_cover_cache[slot] = (cover_cache_entry_t){
        .h1 = h1,
        .h2 = h2,
        .lru = ++s_cover_lru_tick,
        .img = img,
        .tried = tried,
        .valid = true,
    };
}

static bool file_has_save(retro_file_t *file)
{
    if (!file || file->type != RETRO_TYPE_FILE)
        return false;
    if (file->saves == 0xFF)
    {
        char full[RG_PATH_MAX + 1];
        snprintf(full, sizeof(full), "%s/%s", file->folder, file->name);
        uint8_t slot = rg_emu_get_last_used_slot(full);
        file->saves = (slot != 0xFF) ? 1 : 0;
    }
    return file->saves > 0;
}

static bool cover_load_into_cache(retro_file_t *file, bool allow_disk_crc)
{
    if (!file || file->type != RETRO_TYPE_FILE || !file->app || gui.low_memory_mode)
        return false;
    if (gui.show_preview == PREVIEW_MODE_NONE)
        return false;

    bool tried = false;
    if (cover_cache_get(file, &tried) != NULL || tried)
        return false;

    uint32_t order = 0;
    switch (gui.show_preview)
    {
        case PREVIEW_MODE_COVER_SAVE: order = 0x4123; break; // filename png -> crc png -> crc art -> save screenshot
        case PREVIEW_MODE_SAVE_COVER: order = 0x1234; break;
        case PREVIEW_MODE_COVER_ONLY: order = 0x0123; break;
        case PREVIEW_MODE_SAVE_ONLY:  order = 0x0004; break;
        default: return false;
    }

    retro_app_t *app = file->app;
    rg_image_t *loaded = NULL;
    bool aborted = false;

    while (order && !loaded)
    {
        char path[RG_PATH_MAX + 1];
        size_t path_len = 0;
        int type = order & 0xF;
        order >>= 4;

        if (rg_input_read_gamepad())
        {
            aborted = true;
            break;
        }

        if (file->missing_cover & (1 << type))
            continue;

        if (type == 0x1 && app->use_crc_covers)
        {
            if (application_get_file_crc32_quiet(file, allow_disk_crc))
                path_len = snprintf(path, RG_PATH_MAX, "%s/%X/%08X.art", app->paths.covers, (int)(file->checksum >> 28), (int)file->checksum);
            else if (!allow_disk_crc)
                continue; // Retry later when disk CRC scan is allowed
        }
        else if (type == 0x2 && app->use_crc_covers)
        {
            if (application_get_file_crc32_quiet(file, allow_disk_crc))
                path_len = snprintf(path, RG_PATH_MAX, "%s/%X/%08X.png", app->paths.covers, (int)(file->checksum >> 28), (int)file->checksum);
            else if (!allow_disk_crc)
                continue;
        }
        else if (type == 0x3)
        {
            path_len = snprintf(path, RG_PATH_MAX, "%s/%s", app->paths.covers, file->name);
            if (path_len < RG_PATH_MAX - 3)
            {
                const char *ext = rg_extension(file->name) ?: "";
                strcpy(path + path_len - strlen(ext), "png");
            }
        }
        else if (type == 0x4 && file_has_save(file))
        {
            snprintf(path, RG_PATH_MAX, "%s/%s", file->folder, file->name);
            uint8_t last_used_slot = rg_emu_get_last_used_slot(path);
            if (last_used_slot != 0xFF)
            {
                char *preview = rg_emu_get_path(RG_PATH_SCREENSHOT + last_used_slot, path);
                path_len = snprintf(path, RG_PATH_MAX, "%s", preview);
                free(preview);
            }
        }

        if (rg_input_read_gamepad())
        {
            aborted = true;
            break;
        }

        if (path_len > 0 && path_len < RG_PATH_MAX)
        {
            loaded = rg_surface_load_image_file(path, 0);
        }

        if (!loaded && (type == 0x3 || type == 0x4 || file->checksum > 0))
            file->missing_cover |= (1 << type);
    }

    if (aborted)
    {
        if (loaded)
            rg_surface_free(loaded);
        return false;
    }

    // Downscale oversized covers once to fit hero box (128x132) cleanly in PSRAM
    if (loaded && (loaded->width > 128 || loaded->height > 132))
    {
        int nw = 128;
        int nh = (loaded->height * 128) / loaded->width;
        if (nh > 132)
        {
            nh = 132;
            nw = (loaded->width * 132) / loaded->height;
        }
        if (nw < 1) nw = 1;
        if (nh < 1) nh = 1;
        rg_image_t *resized = rg_surface_resize(loaded, nw, nh);
        if (resized)
        {
            rg_surface_free(loaded);
            loaded = resized;
        }
    }

    // Only permanently mark tried when disk CRC was permitted (or cover was found)
    if (loaded || allow_disk_crc || !app->use_crc_covers || file->checksum > 0)
        cover_cache_store(file, loaded, true);

    return (loaded != NULL);
}

// Non-destructive dynamic search filter (works cleanly for 199..1000+ games)
static bool str_icontains(const char *haystack, const char *needle)
{
    if (!needle || !needle[0])
        return true;
    if (!haystack)
        return false;
    for (const char *h = haystack; *h; ++h)
    {
        const char *p = h;
        const char *q = needle;
        while (*p && *q)
        {
            unsigned char cp = (unsigned char)*p;
            unsigned char cq = (unsigned char)*q;
            if (cp >= 'A' && cp <= 'Z') cp += 32;
            if (cq >= 'A' && cq <= 'Z') cq += 32;
            if (cp != cq)
                break;
            p++;
            q++;
        }
        if (*q == 0)
            return true;
    }
    return false;
}

static bool filter_is_active(const tab_t *tab)
{
    return tab && gui.search_query[0] != 0 && s_filter_tab == tab;
}

static int view_get_count(const tab_t *tab)
{
    if (!tab)
        return 0;
    return filter_is_active(tab) ? s_filter_count : tab->listbox.length;
}

static int view_get_cursor(const tab_t *tab)
{
    if (!tab)
        return 0;
    if (filter_is_active(tab))
        return (s_filter_count > 0 && s_filter_cursor >= 0 && s_filter_cursor < s_filter_count) ? s_filter_cursor : 0;
    return (tab->listbox.length > 0 && tab->listbox.cursor >= 0 && tab->listbox.cursor < tab->listbox.length) ? tab->listbox.cursor : 0;
}

static const listbox_item_t *view_get_item(const tab_t *tab, int vidx)
{
    if (!tab || vidx < 0)
        return NULL;
    if (filter_is_active(tab))
    {
        if (vidx >= s_filter_count)
            return NULL;
        int real_idx = s_filter_idx[vidx];
        return (real_idx >= 0 && real_idx < tab->listbox.length) ? &tab->listbox.items[real_idx] : NULL;
    }
    return (vidx < tab->listbox.length) ? &tab->listbox.items[vidx] : NULL;
}

void gui_search_clear(tab_t *tab)
{
    (void)tab;
    gui.search_query[0] = 0;
    s_filter_count = 0;
    s_filter_cursor = 0;
    s_filter_tab = NULL;
}

void gui_search_apply(tab_t *tab, const char *query)
{
    if (!tab)
    {
        gui_search_clear(NULL);
        return;
    }

    char clean[32] = {0};
    if (query)
    {
        while (*query == ' ') query++;
        size_t len = strlen(query);
        if (len >= sizeof(clean))
            len = sizeof(clean) - 1;
        memcpy(clean, query, len);
        while (len > 0 && clean[len - 1] == ' ')
            clean[--len] = 0;
    }

    strncpy(gui.search_query, clean, sizeof(gui.search_query) - 1);
    gui.search_query[sizeof(gui.search_query) - 1] = 0;

    if (gui.search_query[0] == 0)
    {
        s_filter_count = 0;
        s_filter_cursor = 0;
        s_filter_tab = NULL;
        return;
    }

    int prev_real = tab->listbox.cursor;
    int preserved = -1;
    s_filter_count = 0;
    s_filter_tab = tab;

    for (int i = 0; i < tab->listbox.length; ++i)
    {
        const listbox_item_t *it = &tab->listbox.items[i];
        if (!it->arg)
            continue;
        if (str_icontains(it->text, gui.search_query))
        {
            if (s_filter_count >= s_filter_cap)
            {
                int new_cap = (s_filter_cap == 0) ? 64 : (s_filter_cap * 2);
                int *nbuf = realloc(s_filter_idx, (size_t)new_cap * sizeof(int));
                if (!nbuf)
                    break;
                s_filter_idx = nbuf;
                s_filter_cap = new_cap;
            }
            if (i == prev_real)
                preserved = s_filter_count;
            s_filter_idx[s_filter_count++] = i;
        }
    }

    if (s_filter_count > 0)
    {
        s_filter_cursor = (preserved >= 0) ? preserved : 0;
        tab->listbox.cursor = s_filter_idx[s_filter_cursor];
    }
    else
    {
        s_filter_cursor = 0;
    }
}

void gui_scroll_view(tab_t *tab, scroll_whence_t mode, int arg)
{
    if (!tab)
        return;
    if (!filter_is_active(tab))
    {
        if (mode == SCROLL_PAGE && is_astro_theme())
        {
            int target = tab->listbox.cursor + arg * 10;
            if (target < 0) target = 0;
            if (target >= tab->listbox.length) target = tab->listbox.length ? tab->listbox.length - 1 : 0;
            gui_scroll_list(tab, SCROLL_SET, target);
        }
        else
        {
            gui_scroll_list(tab, mode, arg);
        }
        return;
    }

    if (s_filter_count <= 0)
        return;

    int cur = s_filter_cursor;
    if (mode == SCROLL_SET)
    {
        cur = arg;
    }
    else if (mode == SCROLL_LINE)
    {
        cur += arg;
        if (cur >= s_filter_count) cur = 0;
        else if (cur < 0) cur = s_filter_count - 1;
    }
    else if (mode == SCROLL_PAGE)
    {
        cur += arg * 10;
        if (cur >= s_filter_count) cur = s_filter_count - 1;
        else if (cur < 0) cur = 0;
    }

    if (cur < 0) cur = 0;
    if (cur >= s_filter_count) cur = s_filter_count - 1;

    s_filter_cursor = cur;
    tab->listbox.cursor = s_filter_idx[cur];
    sprintf(tab->status[0].left, "%d / %d", (cur + 1) % 10000, s_filter_count % 10000);
    gui_event(TAB_SCROLL, tab);
}

bool gui_prefetch_carousel(tab_t *tab, int step)
{
    if (!tab || !gui.browse)
        return false;
    int count = view_get_count(tab);
    if (count <= 0)
        return false;
    int cur = view_get_cursor(tab);
    int offset = 0;
    bool visible = (step <= 3);
    switch (step)
    {
        case 1: offset = 0; break;                         // center / selected hero first
        case 2: if (count < 3) return false; offset = 1; break;  // next neighbor
        case 3: if (count < 2) return false; offset = -1; break; // prev neighbor
        case 4: if (count < 4) return false; offset = 2; break;  // prefetch +2
        case 5: if (count < 5) return false; offset = -2; break; // prefetch -2
        default: return false;
    }
    int vidx = (cur + offset + count) % count;
    const listbox_item_t *it = view_get_item(tab, vidx);
    retro_file_t *file = it ? (retro_file_t *)it->arg : NULL;
    if (!file || file->type != RETRO_TYPE_FILE)
        return false;

    bool loaded = cover_load_into_cache(file, visible);
    return visible && loaded;
}

typedef struct {
    const ui_btn_icon_t *icon;
    const char *label;
} footer_hint_t;

static void blit_btn_icon_le(uint16_t *fb, int fb_w, int fb_h, const ui_btn_icon_t *icon, int dx, int dy)
{
    if (!fb || !icon || !icon->pixels || !icon->palette_le)
        return;
    for (int sy = 0; sy < icon->h; ++sy)
    {
        int py = dy + sy;
        if ((unsigned)py >= (unsigned)fb_h)
            continue;
        const uint8_t *srow = icon->pixels + sy * icon->w;
        uint16_t *drow = fb + py * fb_w;
        for (int sx = 0; sx < icon->w; ++sx)
        {
            uint8_t idx = srow[sx];
            if (idx == 0 || idx > icon->palette_len)
                continue;
            int px = dx + sx;
            if ((unsigned)px >= (unsigned)fb_w)
                continue;
            drow[px] = icon->palette_le[idx - 1];
        }
    }
}

static void draw_footer_hints(const footer_hint_t *hints, int count)
{
    uint16_t *fb = gui.surface ? gui.surface->data : NULL;
    if (!fb || !hints || count <= 0)
        return;
    int w = gui.width;
    int h = gui.height;
    int fy = h - FOOTER_HEIGHT;

    rg_gui_draw_rect(0, fy, w, FOOTER_HEIGHT, 0, 0, ASTRO_C_FOOTER_BG);
    draw_soft_divider_le(fb, w, h, 8, w - 8, fy, ASTRO_C_FOOTER_BG, ASTRO_RGB565(64, 108, 176));

    int lw[8];
    int n = count > 8 ? 8 : count;
    const int icon_gap = 3;
    int item_gap = 10;
    int total_w = 0;

    for (int i = 0; i < n; ++i)
    {
        lw[i] = TEXT_RECT(hints[i].label, 0).width;
        total_w += (hints[i].icon ? (hints[i].icon->w + icon_gap) : 0) + lw[i];
        if (i < n - 1)
            total_w += item_gap;
    }
    if (total_w > w - 8 && n > 1)
    {
        item_gap = 6;
        total_w = 0;
        for (int i = 0; i < n; ++i)
        {
            total_w += (hints[i].icon ? (hints[i].icon->w + icon_gap) : 0) + lw[i];
            if (i < n - 1)
                total_w += item_gap;
        }
    }

    int x = (w - total_w) / 2;
    if (x < 4) x = 4;

    for (int i = 0; i < n; ++i)
    {
        if (hints[i].icon)
        {
            int iy = fy + 1 + ((FOOTER_HEIGHT - 1 - hints[i].icon->h) / 2);
            blit_btn_icon_le(fb, w, h, hints[i].icon, x, iy);
            x += hints[i].icon->w + icon_gap;
            rg_gui_draw_text(x, fy + 4, lw[i] + 2, hints[i].label, ASTRO_C_WHITE, C_TRANSPARENT, RG_TEXT_NO_PADDING);
        }
        else
        {
            rg_gui_draw_text(x, fy + 4, lw[i] + 2, hints[i].label, ASTRO_C_SLATE, C_TRANSPARENT, RG_TEXT_NO_PADDING);
        }
        x += lw[i] + item_gap;
    }
}

static void draw_search_icon_le(uint16_t *fb, int fb_w, int fb_h, int dx, int dy, uint16_t col_ring)
{
    // Crisp 9x9 8-bit magnifying glass icon
    static const char *const icon[9] = {
        "..CCC....",
        ".CW..C...",
        "CW....C..",
        "C.....C..",
        "C.....C..",
        ".C...CC..",
        "..CCC.YY.",
        ".......YY",
        "........Y",
    };
    for (int y = 0; y < 9; ++y)
    {
        int py = dy + y;
        if ((unsigned)py >= (unsigned)fb_h)
            continue;
        uint16_t *drow = fb + py * fb_w;
        for (int x = 0; x < 9; ++x)
        {
            char ch = icon[y][x];
            if (ch == '.')
                continue;
            int px = dx + x;
            if ((unsigned)px >= (unsigned)fb_w)
                continue;
            drow[px] = (ch == 'W') ? ASTRO_C_WHITE : ((ch == 'Y') ? ASTRO_C_GOLD : col_ring);
        }
    }
}

bool gui_search_prompt(tab_t *tab)
{
    if (!tab || !gui.surface || !gui.surface->data)
        return false;

    static const char *const keys[4][10] = {
        {"A", "B", "C", "D", "E", "F", "G", "H", "I", "J"},
        {"K", "L", "M", "N", "O", "P", "Q", "R", "S", "T"},
        {"U", "V", "W", "X", "Y", "Z", "0", "1", "2", "3"},
        {"4", "5", "6", "7", "8", "9", "_", "<-", "RAZ", "OK"},
    };

    char buf[32] = {0};
    strncpy(buf, gui.search_query, sizeof(buf) - 1);
    int len = (int)strlen(buf);
    int cur_r = 0, cur_c = 0;
    int tick = 0;
    uint32_t prev_keys = 0;

    // Count total real games in tab
    int total_real = 0;
    for (int i = 0; i < tab->listbox.length; ++i)
        if (tab->listbox.items[i].arg) total_real++;

    rg_input_wait_for_key(RG_KEY_ALL, false, 600);
    rg_haptic_play_effect(RG_HAPTIC_EFFECT_TICK_MEDIUM);

    while (true)
    {
        rg_display_sync(true);
        rg_gui_set_surface(gui.surface);

        uint16_t *fb = gui.surface->data;
        int w = gui.width;
        int h = gui.height;

        draw_astro_backdrop(false, false);

        // Header bar
        rg_gui_draw_text(12, 6, 190, _("SEARCH A GAME"), ASTRO_C_GOLD, C_TRANSPARENT, 0);
        int matched = filter_is_active(tab) ? s_filter_count : total_real;
        char cnt[32];
        snprintf(cnt, sizeof(cnt), "%d / %d", matched, total_real);
        rg_gui_draw_text(w - 92, 6, 80, cnt, matched > 0 ? ASTRO_C_CYAN : ASTRO_C_MARS, C_TRANSPARENT, RG_TEXT_ALIGN_RIGHT);
        draw_soft_divider_le(fb, w, h, 12, w - 12, 21, ASTRO_RGB565(22, 34, 68), ASTRO_RGB565(76, 126, 204));

        // Rounded input box
        draw_rounded_rect_le(fb, w, h, 12, 27, 296, 24, ASTRO_RGB565(76, 132, 208), ASTRO_C_PANEL_BG);
        draw_search_icon_le(fb, w, h, 18, 34, ASTRO_C_CYAN);
        char display_q[36];
        snprintf(display_q, sizeof(display_q), "%s%s", buf, ((tick >> 3) & 1) ? "_" : "");
        if (len > 0)
            rg_gui_draw_text(32, 32, 268, display_q, ASTRO_C_WHITE, C_TRANSPARENT, 0);
        else
            rg_gui_draw_text(32, 32, 268, ((tick >> 3) & 1) ? "_" : "Tapez un titre...", ASTRO_C_SLATE, C_TRANSPARENT, 0);

        // Live match preview strip
        if (filter_is_active(tab) && s_filter_count > 0)
        {
            const listbox_item_t *first = view_get_item(tab, 0);
            char pv[96];
            snprintf(pv, sizeof(pv), "> %s", first ? first->text : "");
            rg_gui_draw_text(14, 55, 292, pv, ASTRO_C_GOLD, C_TRANSPARENT, 0);
        }
        else if (filter_is_active(tab) && s_filter_count == 0)
        {
            rg_gui_draw_text(14, 55, 292, _("No results"), ASTRO_C_MARS, C_TRANSPARENT, 0);
        }
        else
        {
            rg_gui_draw_text(14, 55, 292, "Filtre instantane par mot-cle", ASTRO_C_SILVER, C_TRANSPARENT, 0);
        }

        // 10x4 alphabetical key grid
        const int gx0 = 10, gy0 = 74, kw = 29, kh = 31, gap = 1;
        for (int r = 0; r < 4; ++r)
        {
            for (int c = 0; c < 10; ++c)
            {
                int x = gx0 + c * (kw + gap);
                int y = gy0 + r * (kh + gap);
                bool sel = (r == cur_r && c == cur_c);
                bool is_special = (r == 3 && c >= 6);
                rg_color_t bg = sel ? ASTRO_C_SEL_BG : (is_special ? ASTRO_RGB565(20, 32, 66) : ASTRO_C_PANEL_BG);
                rg_color_t bd = sel ? ASTRO_C_GOLD : ((r == 3 && c == 9) ? ASTRO_RGB565(76, 148, 224) : ASTRO_C_CARD_BORDER);
                rg_color_t fg = sel ? ASTRO_C_GOLD : ((r == 3 && c == 9) ? ASTRO_C_CYAN : ASTRO_C_WHITE);
                draw_rounded_rect_le(fb, w, h, x, y, kw, kh, bd, bg);
                rg_gui_draw_text(x, y + 9, kw, keys[r][c], fg, C_TRANSPARENT, RG_TEXT_ALIGN_CENTER);
            }
        }

        // Bottom controls hint with pixel-art button icons
        const footer_hint_t kb_hints[] = {
            {&ui_btn_a,     _("Type")},
            {&ui_btn_b,     _("Clear")},
            {&ui_btn_x,     _("Empty")},
            {&ui_btn_start, _("OK")},
        };
        draw_footer_hints(kb_hints, (int)RG_COUNT(kb_hints));

        rg_gui_set_surface(NULL);
        rg_display_submit(gui.surface, 0);
        rg_system_tick(0);

        ble_companion_process_ui_requests();
        uint32_t ble_key = ble_companion_consume_keys();
        if (ble_key & (RG_KEY_VOL_UP | RG_KEY_VOL_DOWN))
        {
            int vol = rg_audio_get_volume() + ((ble_key & RG_KEY_VOL_UP) ? 5 : -5);
            if (vol < 0) vol = 0;
            if (vol > 100) vol = 100;
            rg_audio_set_volume(vol);
            rg_display_show_volume(vol);
            ble_key &= ~(RG_KEY_VOL_UP | RG_KEY_VOL_DOWN);
        }

        uint32_t pressed_now = rg_input_read_gamepad();
        uint32_t pressed = (pressed_now & ~prev_keys) | ble_key;
        prev_keys = pressed_now;

        if (pressed & RG_KEY_LEFT)
        {
            cur_c = (cur_c + 9) % 10;
            rg_haptic_button_click();
        }
        else if (pressed & RG_KEY_RIGHT)
        {
            cur_c = (cur_c + 1) % 10;
            rg_haptic_button_click();
        }
        else if (pressed & RG_KEY_UP)
        {
            cur_r = (cur_r + 3) % 4;
            rg_haptic_button_click();
        }
        else if (pressed & RG_KEY_DOWN)
        {
            cur_r = (cur_r + 1) % 4;
            rg_haptic_button_click();
        }
        else if (pressed & RG_KEY_A)
        {
            const char *k = keys[cur_r][cur_c];
            rg_haptic_button_click();
            if (strcmp(k, "OK") == 0)
            {
                rg_input_wait_for_key(RG_KEY_A, false, 600);
                break;
            }
            else if (strcmp(k, "RAZ") == 0)
            {
                buf[0] = 0;
                len = 0;
                gui_search_apply(tab, buf);
            }
            else if (strcmp(k, "<-") == 0)
            {
                if (len > 0)
                    buf[--len] = 0;
                gui_search_apply(tab, buf);
            }
            else if (strcmp(k, "_") == 0)
            {
                if (len < 30 && len > 0)
                {
                    buf[len++] = ' ';
                    buf[len] = 0;
                    gui_search_apply(tab, buf);
                }
            }
            else if (len < 30)
            {
                buf[len++] = k[0];
                buf[len] = 0;
                gui_search_apply(tab, buf);
            }
        }
        else if (pressed & RG_KEY_B)
        {
            rg_haptic_button_click();
            if (len > 0)
            {
                buf[--len] = 0;
                gui_search_apply(tab, buf);
            }
            else
            {
                rg_input_wait_for_key(RG_KEY_B, false, 600);
                break;
            }
        }
        else if (pressed & RG_KEY_X)
        {
            rg_haptic_button_click();
            buf[0] = 0;
            len = 0;
            gui_search_apply(tab, buf);
        }
        else if (pressed & RG_KEY_START)
        {
            rg_haptic_button_click();
            rg_input_wait_for_key(RG_KEY_START, false, 600);
            break;
        }
        else if (pressed & (RG_KEY_MENU | RG_KEY_OPTION))
        {
            rg_haptic_button_click();
            rg_input_wait_for_key(RG_KEY_ALL, false, 600);
            break;
        }

        tick++;
        rg_task_delay(30);
    }

    return true;
}

static void draw_save_icon_le(uint16_t *fb, int fb_w, int fb_h, int dx, int dy)
{
    // Crisp 10x10 8-bit floppy disk save icon (cyan/gold shell, white label, navy outline)
    static const char *const icon[10] = {
        ".KKKKKKKK.",
        "KCCWWWWWKK",
        "KCCWCCCWCK",
        "KCCWWWWWCK",
        "KCCCCCCCCK",
        "KCYYYYYYCK",
        "KCYKYYYYCK",
        "KCYYYYYYCK",
        "KCYYYYYYCK",
        ".KKKKKKKK.",
    };
    for (int y = 0; y < 10; ++y)
    {
        int py = dy + y;
        if ((unsigned)py >= (unsigned)fb_h)
            continue;
        uint16_t *drow = fb + py * fb_w;
        for (int x = 0; x < 10; ++x)
        {
            char ch = icon[y][x];
            if (ch == '.')
                continue;
            int px = dx + x;
            if ((unsigned)px >= (unsigned)fb_w)
                continue;
            uint16_t col;
            switch (ch)
            {
                case 'K': col = ASTRO_RGB565(8, 12, 26); break;
                case 'C': col = ASTRO_C_CYAN; break;
                case 'W': col = ASTRO_C_WHITE; break;
                case 'Y': col = ASTRO_C_GOLD; break;
                default:  col = ASTRO_C_WHITE; break;
            }
            drow[px] = col;
        }
    }
}

static void blit_cover_showcase_le(uint16_t *fb, int fb_w, int fb_h, const rg_image_t *img,
                                   int bx, int by, int bw, int bh, int dim256, bool is_center)
{
    if (!fb || !img || !img->data || img->width <= 0 || img->height <= 0 || bw <= 0 || bh <= 0)
        return;

    int dw = bw;
    int dh = (img->height * bw) / img->width;
    if (dh > bh)
    {
        dh = bh;
        dw = (img->width * bh) / img->height;
    }
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;

    int ox = bx + (bw - dw) / 2;
    int oy = by + (bh - dh) / 2;

    // Subtle drop shadow + clean thin frame (no plastic cartridge shell)
    rg_gui_draw_rect(ox + 3, oy + 3, dw + 2, dh + 2, 0, 0, ASTRO_RGB565(4, 6, 14));
    rg_gui_draw_rect(ox - 1, oy - 1, dw + 2, dh + 2, 1,
                     is_center ? ASTRO_C_CYAN : ASTRO_C_CARD_BORDER,
                     ASTRO_RGB565(8, 12, 24));

    for (int y = 0; y < dh; ++y)
    {
        int py = oy + y;
        if ((unsigned)py >= (unsigned)fb_h)
            continue;
        int sy = (y * img->height) / dh;
        const uint16_t *srow = (const uint16_t *)((const uint8_t *)img->data + sy * img->stride);
        uint16_t *drow = fb + py * fb_w;
        for (int x = 0; x < dw; ++x)
        {
            int px = ox + x;
            if ((unsigned)px >= (unsigned)fb_w)
                continue;
            int sx = (x * img->width) / dw;
            uint16_t p = srow[sx];
            if (p != C_TRANSPARENT)
                drow[px] = (dim256 < 256) ? dim565_le_local(p, dim256) : p;
        }
    }

    if (is_center)
    {
        // Minimal glowing gold corner brackets around the cover image
        int fx = ox - 4, fy = oy - 4, fw = dw + 8, fh = dh + 8;
        rg_gui_draw_rect(fx, fy, 10, 2, 0, 0, ASTRO_C_GOLD);
        rg_gui_draw_rect(fx, fy, 2, 10, 0, 0, ASTRO_C_GOLD);
        rg_gui_draw_rect(fx + fw - 10, fy, 10, 2, 0, 0, ASTRO_C_GOLD);
        rg_gui_draw_rect(fx + fw - 2, fy, 2, 10, 0, 0, ASTRO_C_GOLD);
        rg_gui_draw_rect(fx, fy + fh - 2, 10, 2, 0, 0, ASTRO_C_GOLD);
        rg_gui_draw_rect(fx, fy + fh - 10, 2, 10, 0, 0, ASTRO_C_GOLD);
        rg_gui_draw_rect(fx + fw - 10, fy + fh - 2, 10, 2, 0, 0, ASTRO_C_GOLD);
        rg_gui_draw_rect(fx + fw - 2, fy + fh - 10, 2, 10, 0, 0, ASTRO_C_GOLD);
    }
}

static void gui_draw_game_list(tab_t *tab)
{
    uint16_t *fb = gui.surface ? gui.surface->data : NULL;
    if (!fb)
        return;
    int w = gui.width;
    int h = gui.height;

    draw_astro_backdrop(false, false);

    // Top bar (y=0..30): authentic console wordmark left + status icons top-right + discreet counter below
    const console_logo_t *hdr_logo = find_console_logo(tab->name);
    if (hdr_logo)
        blit_console_logo_left_le(fb, w, h, hdr_logo, 10, 15, 148, 22, ASTRO_C_WHITE, 255, 2, 28);
    else
        blit_localized_wordmark_le(fb, w, h, gui_get_tab_label(tab), 10, 15, 160, 20, ASTRO_C_WHITE, 255, 2, 28, true);

    int vcount = view_get_count(tab);
    int vcur = view_get_cursor(tab);
    bool filtered = filter_is_active(tab);
    const listbox_item_t *cur_item = (vcount > 0) ? view_get_item(tab, vcur) : NULL;
    bool has_games = (vcount > 0 && cur_item && cur_item->arg != NULL);

    rg_gui_draw_icons();
    if (has_games)
    {
        char cnt[28];
        snprintf(cnt, sizeof(cnt), "%d / %d", vcur + 1, vcount);
        rg_gui_draw_text(w - 78, 16, 68, cnt, ASTRO_C_SILVER, C_TRANSPARENT, RG_TEXT_ALIGN_RIGHT);
    }
    draw_soft_divider_le(fb, w, h, 8, w - 8, 30, ASTRO_RGB565(16, 26, 54), ASTRO_RGB565(76, 132, 208));

    // Left column (x=8, w=186): compact rounded search pill (y=34..51)
    const int lx = 8, lw = 186;
    draw_rounded_rect_le(fb, w, h, lx, 34, lw, 17,
                         filtered ? ASTRO_C_GOLD : ASTRO_RGB565(52, 84, 138),
                         ASTRO_RGB565(12, 19, 42));
    draw_search_icon_le(fb, w, h, lx + 5, 38, filtered ? ASTRO_C_GOLD : ASTRO_C_CYAN);
    if (filtered)
    {
        rg_gui_draw_text(lx + 18, 37, lw - 54, gui.search_query, ASTRO_C_GOLD, C_TRANSPARENT, 0);
        blit_btn_icon_le(fb, w, h, &ui_btn_x, lx + lw - 34, 36);
        blit_btn_icon_le(fb, w, h, &ui_btn_b, lx + lw - 18, 36);
    }
    else
    {
        rg_gui_draw_text(lx + 18, 37, lw - 40, _("Search..."), ASTRO_C_SLATE, C_TRANSPARENT, 0);
        blit_btn_icon_le(fb, w, h, &ui_btn_x, lx + lw - 19, 36);
    }

    // Left column: modern rounded cosmic list card (x=8, y=55, w=186, h=162) with 10 airy rows
    const int box_y = 55, box_h = 162;
    const int ly = 61, row_h = 15, vis_rows = 10;
    const uint16_t list_fill = ASTRO_RGB565(10, 16, 36);
    const uint16_t list_border = ASTRO_RGB565(38, 62, 108);
    const uint16_t row_hairline = ASTRO_RGB565(16, 26, 52);
    const uint16_t sel_fill = ASTRO_RGB565(26, 52, 110);
    const uint16_t sel_border = ASTRO_RGB565(96, 176, 248);
    const uint16_t sel_sheen = ASTRO_RGB565(46, 86, 156);

    draw_rounded_rect_le(fb, w, h, lx, box_y, lw, box_h, list_border, list_fill);
    rg_gui_draw_rect(lx + 5, box_y + 1, lw - 10, 1, 0, 0, ASTRO_RGB565(26, 42, 78));

    if (vcount > 0)
    {
        int top_idx = vcur - (vis_rows / 2);
        if (top_idx > vcount - vis_rows)
            top_idx = vcount - vis_rows;
        if (top_idx < 0)
            top_idx = 0;

        for (int r = 0; r < vis_rows; ++r)
        {
            int idx = top_idx + r;
            if (idx >= vcount)
                break;
            const listbox_item_t *it = view_get_item(tab, idx);
            if (!it)
                continue;
            bool selected = (idx == vcur);
            int ry = ly + r * row_h;

            if (selected)
            {
                draw_rounded_rect_le(fb, w, h, lx + 4, ry, lw - 8, row_h, sel_border, sel_fill);
                rg_gui_draw_rect(lx + 7, ry + 1, lw - 14, 1, 0, 0, sel_sheen);
                rg_gui_draw_rect(lx + 7, ry + 3, 2, 9, 0, 0, ASTRO_C_GOLD);
            }
            else if (r + 1 < vis_rows && idx + 1 < vcount && (idx + 1) != vcur)
            {
                rg_gui_draw_rect(lx + 10, ry + row_h - 1, lw - 20, 1, 0, 0, row_hairline);
            }

            const retro_file_t *rf = (const retro_file_t *)it->arg;
            bool row_saved = (rf && rf->type == RETRO_TYPE_FILE && rf->saves > 0 && rf->saves != 0xFF);
            int text_w = lw - (row_saved ? 24 : 18);
            rg_gui_draw_text(lx + 12, ry + 2, text_w, it->text,
                             selected ? ASTRO_C_WHITE : ASTRO_C_SILVER,
                             C_TRANSPARENT, 0);
            if (row_saved)
                rg_gui_draw_rect(lx + lw - 11, ry + 6, 3, 3, 0, 0, ASTRO_C_GOLD);
        }

        // Slim floating scrollbar (x=196, y=58, w=3, h=156) with soft pill tips
        if (vcount > vis_rows)
        {
            int sb_x = 196, sb_y = 58, sb_h = 156;
            const uint16_t track_col = ASTRO_RGB565(16, 26, 52);
            const uint16_t thumb_edge = ASTRO_RGB565(42, 132, 196);
            rg_gui_draw_rect(sb_x, sb_y, 3, sb_h, 0, 0, track_col);
            int thumb_h = (sb_h * vis_rows) / vcount;
            if (thumb_h < 14) thumb_h = 14;
            int max_off = vcount - vis_rows;
            int thumb_y = sb_y + ((sb_h - thumb_h) * top_idx) / (max_off > 0 ? max_off : 1);
            rg_gui_draw_rect(sb_x, thumb_y, 3, thumb_h, 0, 0, ASTRO_C_CYAN);
            fb[thumb_y * w + sb_x] = thumb_edge;
            fb[thumb_y * w + sb_x + 2] = thumb_edge;
            fb[(thumb_y + thumb_h - 1) * w + sb_x] = thumb_edge;
            fb[(thumb_y + thumb_h - 1) * w + sb_x + 2] = thumb_edge;
        }
    }
    else
    {
        rg_gui_draw_text(lx + 6, box_y + 62, lw - 12,
                         filtered ? _("No games found") : _("No games"),
                         ASTRO_C_MARS, C_TRANSPARENT, RG_TEXT_ALIGN_CENTER);
        if (filtered)
        {
            const char *msg = _("Clear search");
            int mw = TEXT_RECT(msg, 0).width;
            int total = ui_btn_b.w + 4 + mw;
            int sx = lx + (lw - total) / 2;
            blit_btn_icon_le(fb, w, h, &ui_btn_b, sx, box_y + 80);
            rg_gui_draw_text(sx + ui_btn_b.w + 4, box_y + 82, mw + 4, msg, ASTRO_C_CYAN, C_TRANSPARENT, RG_TEXT_NO_PADDING);
        }
    }

    // Right column: full-height rounded showcase card (x=201, y=34, w=111, h=183)
    const int rx = 201, ry = 34, rw = 111, rh = 183;
    draw_rounded_rect_le(fb, w, h, rx, ry, rw, rh, ASTRO_RGB565(56, 92, 156), ASTRO_C_PANEL_BG);
    rg_gui_draw_rect(rx + 6, ry + 1, rw - 12, 1, 0, 0, ASTRO_RGB565(34, 54, 98));

    retro_file_t *cf = has_games ? (retro_file_t *)cur_item->arg : NULL;
    rg_image_t *cimg = cf ? cover_cache_get(cf, NULL) : NULL;
    if (!cimg && has_games)
        cimg = tab->preview;

    if (cimg)
    {
        blit_cover_showcase_le(fb, w, h, cimg, rx + 4, ry + 6, rw - 8, 132, 256, false);
    }
    else
    {
        const char *sys_key = (cf && cf->app) ? cf->app->short_name : tab->name;
        const console_logo_t *ph_logo = find_console_logo(sys_key);
        if (ph_logo)
        {
            blit_console_logo_alpha_le(fb, w, h, ph_logo, rx + rw / 2, ry + 62,
                                       rw - 18, 34, ASTRO_C_WHITE, 110, ry + 8, ry + 134);
        }
        rg_gui_draw_text(rx + 4, ry + 96, rw - 8, has_games ? _("No preview") : "---",
                         ASTRO_C_SLATE, C_TRANSPARENT, RG_TEXT_ALIGN_CENTER);
    }

    // Inner soft divider separating artwork and badges (y=178)
    draw_soft_divider_le(fb, w, h, rx + 10, rx + rw - 10, 178, ASTRO_C_PANEL_BG, ASTRO_RGB565(60, 96, 158));

    // Balanced rounded metadata pills (y=185..205)
    if (cf && cf->type == RETRO_TYPE_FILE)
    {
        bool has_save = file_has_save(cf);
        bool show_sys = (strcasecmp(tab->name, "all") == 0 || strcasecmp(tab->name, "favorite") == 0 || strcasecmp(tab->name, "recent") == 0) && cf->app;
        if (show_sys && has_save)
        {
            char sb[8];
            const char *slbl = get_short_tab_label(cf->app->short_name, sb, sizeof(sb));
            draw_rounded_rect_le(fb, w, h, rx + 6, 185, 44, 20, ASTRO_RGB565(72, 128, 204), ASTRO_RGB565(18, 30, 58));
            rg_gui_draw_text(rx + 6, 190, 44, slbl, ASTRO_C_CYAN, C_TRANSPARENT, RG_TEXT_ALIGN_CENTER);

            draw_rounded_rect_le(fb, w, h, rx + 54, 185, 51, 20, ASTRO_C_GOLD, ASTRO_RGB565(20, 34, 68));
            draw_save_icon_le(fb, w, h, rx + 58, 190);
            rg_gui_draw_text(rx + 70, 190, 32, "Sauv.", ASTRO_C_GOLD, C_TRANSPARENT, 0);
        }
        else if (has_save)
        {
            int px = rx + (rw - 60) / 2;
            draw_rounded_rect_le(fb, w, h, px, 185, 60, 20, ASTRO_C_GOLD, ASTRO_RGB565(20, 34, 68));
            draw_save_icon_le(fb, w, h, px + 7, 190);
            rg_gui_draw_text(px + 20, 190, 34, "Sauv.", ASTRO_C_GOLD, C_TRANSPARENT, 0);
        }
        else
        {
            char sb[8];
            const char *slbl = get_short_tab_label((cf->app) ? cf->app->short_name : tab->name, sb, sizeof(sb));
            int px = rx + (rw - 58) / 2;
            draw_rounded_rect_le(fb, w, h, px, 185, 58, 20, ASTRO_RGB565(72, 128, 204), ASTRO_RGB565(18, 30, 58));
            rg_gui_draw_text(px, 190, 58, slbl, ASTRO_C_CYAN, C_TRANSPARENT, RG_TEXT_ALIGN_CENTER);
        }
    }

    // Bottom footer bar with 3D pixel-art button sprites
    if (filtered)
    {
        const footer_hint_t hints[] = {
            {&ui_btn_a,   _("Play")},
            {&ui_btn_x,   _("Edit")},
            {&ui_btn_b,   _("Clear")},
            {&ui_btn_sel, _("Menu")},
        };
        draw_footer_hints(hints, (int)RG_COUNT(hints));
    }
    else
    {
        const footer_hint_t hints[] = {
            {&ui_btn_a,   _("Play")},
            {&ui_btn_x,   _("Search")},
            {&ui_btn_sel, _("Menu")},
            {&ui_btn_b,   _("Back")},
        };
        draw_footer_hints(hints, (int)RG_COUNT(hints));
    }
}

static void gui_draw_home_wheel(tab_t *active_tab, float anim_offset)
{
    uint16_t *fb = gui.surface ? gui.surface->data : NULL;
    if (!fb)
        return;
    int w = gui.width;
    int h = gui.height;
    const int clip_y0 = 35;
    const int clip_y1 = h - FOOTER_HEIGHT - 2; // 220

    draw_astro_backdrop(true, false);

    // Top header: 1980s ASTROGO logo + status icons + soft single-tone fading divider
    boot_anim_blit_logo_le(fb, w, h, (w - 136) / 2, 5, true);
    rg_gui_draw_icons();
    draw_soft_divider_le(fb, w, h, 14, w - 14, 32, ASTRO_RGB565(22, 34, 68), ASTRO_RGB565(76, 132, 208));

    // Collect tabs visible on home wheel
    tab_t *vis[32];
    int vis_count = 0;
    int sel_pos = 0;
    bool active_visible = false;
    for (size_t i = 0; i < gui.tabs_count && vis_count < 32; ++i)
    {
        if (gui_is_tab_visible_home(gui.tabs[i]))
        {
            if (gui.tabs[i] == active_tab)
            {
                sel_pos = vis_count;
                active_visible = true;
            }
            vis[vis_count++] = gui.tabs[i];
        }
    }
    if (vis_count > 0 && !active_visible)
    {
        active_tab = vis[0];
        sel_pos = 0;
    }

    if (vis_count > 0)
    {
        // Frameless RetroPie-style brand logo wheel (zero box / zero encadré)
        static const int draw_order[5] = {-2, 2, -1, 1, 0};
        for (int k = 0; k < 5; ++k)
        {
            int s = draw_order[k];
            if (vis_count == 1 && s != 0)
                continue;
            if (vis_count == 2 && (s < -1 || s > 0))
                continue;
            if (vis_count == 3 && (s < -1 || s > 1))
                continue;
            if (vis_count == 4 && s == -2)
                continue;

            int idx = (sel_pos + s + vis_count * 4) % vis_count;
            tab_t *t = vis[idx];
            float p = (float)s + anim_offset;
            float d = fabsf(p);

            int cy;
            if (d <= 1.0f)
                cy = 126 + (int)(p * 44.0f);
            else
                cy = 126 + (int)((p > 0.0f ? 1.0f : -1.0f) * (44.0f + (d - 1.0f) * 34.0f));

            int max_w, max_h;
            uint8_t alpha;
            if (d <= 1.0f)
            {
                float t_val = 1.0f - d;
                max_w = 152 + (int)(112.0f * t_val); // 264 -> 152 px
                max_h = 22 + (int)(20.0f * t_val);   // 42 -> 22 px
                alpha = (uint8_t)(86 + (int)(169.0f * t_val)); // 255 -> 86
            }
            else
            {
                float t2 = d - 1.0f;
                if (t2 > 1.0f) t2 = 1.0f;
                max_w = 152 - (int)(40.0f * t2);     // 152 -> 112 px
                max_h = 22 - (int)(6.0f * t2);       // 22 -> 16 px
                alpha = (uint8_t)(86 - (int)(50.0f * t2)); // 86 -> 36
            }

            const bool is_empty = t->empty;
            uint16_t logo_col = is_empty ? ASTRO_RGB565(136, 154, 188) : ASTRO_C_WHITE;
            if (is_empty)
            {
                if (d <= 0.5f)
                    alpha = 42;
                else if (d <= 1.2f)
                    alpha = 16;
                else
                    alpha = 8;
            }

            const console_logo_t *logo = find_console_logo(t->name);
            if (logo)
            {
                blit_console_logo_alpha_le(fb, w, h, logo, w / 2, cy, max_w, max_h,
                                           logo_col, alpha, clip_y0, clip_y1);
            }
            else
            {
                blit_localized_wordmark_le(fb, w, h, gui_get_tab_label(t), w / 2, cy, max_w, max_h,
                                           logo_col, alpha, clip_y0, clip_y1, false);
            }
        }

        // Discreet frameless counter bottom-right above footer
        char cnt[20];
        snprintf(cnt, sizeof(cnt), "%d / %d", sel_pos + 1, vis_count);
        rg_gui_draw_text(w - 64, 206, 54, cnt, ASTRO_C_SLATE, C_TRANSPARENT, RG_TEXT_ALIGN_RIGHT);
    }

    // Bottom footer: clean "Aucun jeu" status replaces [A] Ouvrir when console is empty (zero overlap on wheel)
    if (active_tab && active_tab->empty)
    {
        const footer_hint_t hints[] = {
            {&ui_btn_dpad,  _("Select")},
            {NULL,          _("No games")},
            {&ui_btn_start, _("Options")},
        };
        draw_footer_hints(hints, (int)RG_COUNT(hints));
    }
    else
    {
        const footer_hint_t hints[] = {
            {&ui_btn_dpad,  _("Select")},
            {&ui_btn_a,     _("Open")},
            {&ui_btn_start, _("Options")},
        };
        draw_footer_hints(hints, (int)RG_COUNT(hints));
    }
}

void gui_animate_home_wheel(int dir)
{
    if (gui.browse || !is_astro_theme() || !gui.surface)
    {
        gui_redraw();
        return;
    }

    tab_t *tab = gui_get_current_tab();
    if (!tab)
        return;

    static const float steps[5] = {0.85f, 0.52f, 0.26f, 0.10f, 0.0f};
    uint32_t start_seq = rg_input_get_change_seq();

    for (int i = 0; i < 5; ++i)
    {
        if (i < 4 && rg_input_get_change_seq() != start_seq)
            break;

        rg_display_sync(true);
        rg_gui_set_surface(gui.surface);
        gui_draw_home_wheel(tab, (float)dir * steps[i]);
        rg_gui_set_surface(NULL);
        rg_display_submit(gui.surface, 0);

        if (i < 4)
            rg_task_delay(12);
    }

    // Always ensure final settled frame (offset = 0) is drawn
    if (rg_input_get_change_seq() != start_seq)
    {
        rg_display_sync(true);
        rg_gui_set_surface(gui.surface);
        gui_draw_home_wheel(tab, 0.0f);
        rg_gui_set_surface(NULL);
        rg_display_submit(gui.surface, 0);
    }
}

void gui_redraw(void)
{
    rg_display_sync(true);
    rg_gui_set_surface(gui.surface);

    tab_t *tab = gui_get_current_tab();
    if (!tab)
    {
        RG_LOGW("No tab to redraw...");
    }
    else if (gui.browse && is_astro_theme())
    {
        gui_draw_game_list(tab);
    }
    else if (gui.browse)
    {
        gui_draw_background(tab, 4);
        gui_draw_header(tab, 0);
        gui_draw_status(tab);
        gui_draw_list(tab);
        gui_draw_preview(tab);
        if (is_astro_theme() && gui.surface && gui.surface->data)
        {
            const footer_hint_t hints[] = {
                {&ui_btn_a,  _("Play")},
                {&ui_btn_b,  _("Back")},
                {&ui_btn_lr, "Sys"},
            };
            draw_footer_hints(hints, (int)RG_COUNT(hints));
        }
    }
    else if (is_astro_theme())
    {
        gui_draw_home_wheel(tab, 0.0f);
    }
    else
    {
        gui_draw_background(tab, 0);
        gui_draw_header(tab, (gui.height - HEADER_HEIGHT) / 2);
        gui_draw_tab_indicator();
    }

    rg_gui_set_surface(NULL);
    rg_display_submit(gui.surface, 0);
}

void gui_draw_preview(tab_t *tab)
{
    if (tab->preview)
    {
        int height = RG_MIN(tab->preview->height, PREVIEW_HEIGHT);
        int width = RG_MIN(tab->preview->width, PREVIEW_WIDTH);
        int bot_pad = is_astro_theme() ? (FOOTER_HEIGHT + 2) : 0;
        int x = gui.width - width - 2;
        int y = gui.height - bot_pad - height;
        rg_gui_draw_image(x, y, width, height, true, tab->preview);
        if (is_astro_theme())
            rg_gui_draw_rect(x - 1, y - 1, width + 2, height + 2, 1, ASTRO_C_CYAN, C_NONE);
    }
}

void gui_draw_background(tab_t *tab, int shade)
{
    // In Astro-Go themes (unless an external SD theme overrides background), use our unified astronomical backdrop
    if (is_astro_theme() && !rg_gui_get_theme_name())
    {
        draw_astro_backdrop(shade == 0, (shade > 0 && !tab->preview));
        return;
    }

    // We can't losslessly change shade, must reload!
    if (tab->background && tab->background_shade > 0 && tab->background_shade != shade)
    {
        rg_surface_free(tab->background);
        tab->background = NULL;
    }

    if (!tab->background)
    {
        tab->background = gui_get_image("background", tab->name); // Try background_<tabname>.png
        if (!tab->background)
            tab->background = gui_get_image("background", NULL); // Fallback to a background.png
        tab->background_shade = 0;
        if (tab->background && (tab->background->width != gui.width || tab->background->height != gui.height))
        {
            rg_image_t *temp = rg_surface_resize(tab->background, gui.width, gui.height);
            if (temp)
            {
                rg_surface_free(tab->background);
                tab->background = temp;
            }
        }
    }

    if (tab->background && tab->background_shade != shade && shade > 0)
    {
        rg_image_t *img = tab->background;
        for (int y = 0; y < img->height; ++y)
        {
            uint16_t *line = img->data + y * img->stride;
            for (int x = 0; x < img->width; ++x)
            {
                int pixel = line[x];
                int r = ((pixel >> 11) & 0x1F) / shade;
                int g = ((pixel >> 5) & 0x3F) / shade;
                int b = ((pixel) & 0x1F) / shade;
                line[x] = ((r & 0x1F) << 11) | ((g & 0x3F) << 5) | ((b & 0x1F) << 0);
            }
        }
        tab->background_shade = shade;
    }

    if (tab->background)
        rg_gui_draw_image(0, 0, gui.width, gui.height, false, tab->background);
    else
        rg_gui_draw_rect(0, 0, gui.width, gui.height, 0, 0, gui.theme->background);
}

void gui_draw_header(tab_t *tab, int offset)
{
    if (!tab->banner)
        tab->banner = gui_get_image("banner", tab->name);
    if (!tab->logo)
        tab->logo = gui_get_image("logo", tab->name);

    rg_gui_draw_image(0, offset, LOGO_WIDTH, HEADER_HEIGHT, false, tab->logo);
    if (tab->banner)
        rg_gui_draw_image(LOGO_WIDTH + 1, offset + 8, 0, HEADER_HEIGHT - 8, false, tab->banner);
    else
        rg_gui_draw_text(LOGO_WIDTH + 8, offset + 8, 0, tab->desc, gui.theme->foreground, C_TRANSPARENT, RG_TEXT_BIGGER);

    if (offset == 0 && (gui.color_theme % RG_COUNT(gui.themes)) != 3)
    {
        rg_gui_draw_rect(8, HEADER_HEIGHT + 1, gui.width - 16, 1, 0, 0, ASTRO_RGB565(76, 126, 204));
    }
}

void gui_draw_tab_indicator(void)
{
    if (gui.tabs_count <= 0)
        return;
    const int step = 9;
    int total_w = ((int)gui.tabs_count - 1) * step + 6;
    int x0 = (gui.width - total_w) / 2;
    int y0 = gui.height - 14;
    for (int i = 0; i < (int)gui.tabs_count; ++i)
    {
        int x = x0 + i * step;
        if (i == gui.selected_tab)
            rg_gui_draw_rect(x, y0 - 1, 6, 4, 0, 0, ASTRO_C_GOLD);
        else
            rg_gui_draw_rect(x + 1, y0, 3, 2, 0, 0, ASTRO_C_SLATE);
    }
}

void gui_draw_status(tab_t *tab)
{
    const int status_x = LOGO_WIDTH + 12;
    const int status_y = HEADER_HEIGHT - 16;
    char *txt_left = tab->status[tab->status[1].left[0] ? 1 : 0].left;
    char *txt_right = tab->status[tab->status[1].right[0] ? 1 : 0].right;

    rg_gui_draw_text(status_x, status_y, gui.width - status_x, txt_right, gui.theme->foreground, C_TRANSPARENT, RG_TEXT_ALIGN_RIGHT);
    rg_gui_draw_text(status_x, status_y, 0, txt_left, gui.theme->foreground, C_TRANSPARENT, RG_TEXT_ALIGN_LEFT);
    rg_gui_draw_icons();
}

void gui_draw_list(tab_t *tab)
{
    rg_color_t fg[2] = {gui.theme->list.standard_fg, gui.theme->list.selected_fg};
    rg_color_t bg[2] = {gui.theme->list.standard_bg, gui.theme->list.selected_bg};

    const listbox_t *list = &tab->listbox;
    int line_height, top = HEADER_HEIGHT + 6;
    int foot = is_astro_theme() ? FOOTER_HEIGHT : 0;
    int lines = max_visible_lines(tab, &line_height);
    int line_offset = 0;

    if (tab->navpath)
    {
        char buffer[64];
        snprintf(buffer, 63, "[%s]",  tab->navpath);
        top += rg_gui_draw_text(0, top, gui.width, buffer, gui.theme->foreground, C_TRANSPARENT, 0).height;
    }

    top += ((gui.height - foot - top) - (lines * line_height)) / 2;

    if (gui.scroll_mode == SCROLL_MODE_PAGING)
    {
        line_offset = (list->cursor / lines) * lines;
    }
    else // (gui.scroll_mode == SCROLL_MODE_CENTER)
    {
        line_offset = list->cursor - (lines / 2);
    }

    for (int i = 0; i < lines; i++)
    {
        int idx = line_offset + i;
        int selected = idx == list->cursor;
        char *label = (idx >= 0 && idx < list->length) ? list->items[idx].text : "";
        int row_y = top;
        int rh = rg_gui_draw_text(is_astro_theme() ? 6 : 0, row_y, gui.width - (is_astro_theme() ? 6 : 0),
                                  label, fg[selected], bg[selected], 0).height;
        if (is_astro_theme() && selected)
        {
            rg_gui_draw_rect(0, row_y, 6, rh, 0, 0, bg[selected]);
            rg_gui_draw_rect(0, row_y, 3, rh, 0, 0, ASTRO_C_GOLD);
        }
        top += rh;
    }
}

void gui_set_preview(tab_t *tab, rg_image_t *preview)
{
    if (!tab)
        return;

    if (tab->preview)
        rg_surface_free(tab->preview);

    tab->preview = preview;
}

void gui_load_preview(tab_t *tab)
{
    listbox_item_t *item = gui_get_selected_item(tab);
    bool show_missing_cover = false;
    uint32_t order;

    gui_set_preview(tab, NULL);

    if (!item || !item->arg || gui.low_memory_mode)
        return;

    switch (gui.show_preview)
    {
        case PREVIEW_MODE_COVER_SAVE:
            show_missing_cover = true;
            order = 0x4123;
            break;
        case PREVIEW_MODE_SAVE_COVER:
            show_missing_cover = true;
            order = 0x1234;
            break;
        case PREVIEW_MODE_COVER_ONLY:
            show_missing_cover = true;
            order = 0x0123;
            break;
        case PREVIEW_MODE_SAVE_ONLY:
            show_missing_cover = false;
            order = 0x0004;
            break;
        default:
            show_missing_cover = false;
            order = 0x0000;
    }

    retro_file_t *file = item->arg;
    retro_app_t *app = file->app;
    uint32_t errors = 0;

    while (order && !tab->preview)
    {
        char path[RG_PATH_MAX + 1];
        size_t path_len = 0;
        int type = order & 0xF;

        order >>= 4;

        // Give up on any button press to improve responsiveness
        if ((gui.joystick |= rg_input_read_gamepad()))
            break;

        if (file->missing_cover & (1 << type))
            continue;

        if (type == 0x1 && app->use_crc_covers && application_get_file_crc32(file)) // Game cover (old format)
            path_len = snprintf(path, RG_PATH_MAX, "%s/%X/%08X.art", app->paths.covers, (int)(file->checksum >> 28), (int)file->checksum);
        else if (type == 0x2 && app->use_crc_covers && application_get_file_crc32(file)) // Game cover (png)
            path_len = snprintf(path, RG_PATH_MAX, "%s/%X/%08X.png", app->paths.covers, (int)(file->checksum >> 28), (int)file->checksum);
        else if (type == 0x3) // Game cover (based on filename)
        {
            path_len = snprintf(path, RG_PATH_MAX, "%s/%s", app->paths.covers, file->name);
            if (path_len < RG_PATH_MAX - 3) // Don't bother if we already have an overflow
                strcpy(path + path_len - strlen(rg_extension(file->name) ?: ""), "png");
        }
        else if (type == 0x4 && file->saves > 0) // Save state screenshot (png)
        {
            snprintf(path, RG_PATH_MAX, "%s/%s", file->folder, file->name);
            uint8_t last_used_slot = rg_emu_get_last_used_slot(path);
            if (last_used_slot != 0xFF)
            {
                char *preview = rg_emu_get_path(RG_PATH_SCREENSHOT + last_used_slot, path);
                path_len = snprintf(path, RG_PATH_MAX, "%s", preview);
                free(preview);
            }
        }

        if (path_len > 0 && path_len < RG_PATH_MAX)
        {
            RG_LOGD("Looking for %s", path);
            gui_set_preview(tab, rg_surface_load_image_file(path, 0));
            // if (!tab->preview && rg_storage_exists(path))
            //     errors++;
        }

        file->missing_cover |= (tab->preview ? 0 : 1) << type;
    }

    if (!tab->preview && file->checksum && (show_missing_cover || errors))
    {
        RG_LOGD("No image found for '%s'\n", file->name);
        gui_set_status(tab, NULL, errors ? "Bad cover" : "No cover");
        // gui_draw_status(tab);
        // tab->preview = gui_get_image("cover", file->app);
    }
}
