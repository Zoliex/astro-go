#include <rg_system.h>
#include <sys/time.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#endif

#include "applications.h"
#include "ble_companion.h"
#include "bookmarks.h"
#include "browser.h"
#include "gui.h"
#include "webui.h"
#include "updater.h"
#include "boot_anim.h"
#include "usb_msc.h"

static rg_app_t *app;

#define SETTING_WEBUI "HTTPFileServer"

static rg_gui_event_t toggle_tab_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    tab_t *tab = gui.tabs[option->arg];
    if (event == RG_DIALOG_PREV || event == RG_DIALOG_NEXT || event == RG_DIALOG_ENTER)
    {
        tab->enabled = !tab->enabled;
    }
    strcpy(option->value, tab->enabled ? _("Show") : _("Hide"));
    return RG_DIALOG_VOID;
}

static rg_gui_event_t toggle_tabs_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    if (event == RG_DIALOG_ENTER)
    {
        rg_gui_option_t options[gui.tabs_count + 1];
        rg_gui_option_t *opt = options;

        for (size_t i = 0; i < gui.tabs_count; ++i)
        {
            if (strcasecmp(gui.tabs[i]->name, "settings") == 0)
                continue;
            *opt++ = (rg_gui_option_t){i, gui.tabs[i]->name, "...", 1, &toggle_tab_cb};
        }
        *opt++ = (rg_gui_option_t)RG_DIALOG_END;

        rg_gui_dialog(option->label, options, 0);
    }
    return RG_DIALOG_VOID;
}

static rg_gui_event_t scroll_mode_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    const char *modes[SCROLL_MODE_COUNT] = {_("Center"), _("Paging")};
    const int max = SCROLL_MODE_COUNT - 1;

    if (event == RG_DIALOG_PREV && --gui.scroll_mode < 0)
        gui.scroll_mode = max;
    if (event == RG_DIALOG_NEXT && ++gui.scroll_mode > max)
        gui.scroll_mode = 0;

    gui.scroll_mode %= SCROLL_MODE_COUNT;

    if (event == RG_DIALOG_PREV || event == RG_DIALOG_NEXT)
        return RG_DIALOG_REDRAW;

    strcpy(option->value, modes[gui.scroll_mode]);
    return RG_DIALOG_VOID;
}

static rg_gui_event_t start_screen_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    const char *modes[START_SCREEN_COUNT] = {_("Auto"), _("Carousel"), _("Browser")};
    const int max = START_SCREEN_COUNT - 1;

    if (event == RG_DIALOG_PREV && --gui.start_screen < 0)
        gui.start_screen = max;
    if (event == RG_DIALOG_NEXT && ++gui.start_screen > max)
        gui.start_screen = 0;

    gui.start_screen %= START_SCREEN_COUNT;

    strcpy(option->value, modes[gui.start_screen]);
    return RG_DIALOG_VOID;
}

static rg_gui_event_t show_preview_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    const char *modes[] = {_("None"), _("Cover,Save"), _("Save,Cover"), _("Cover only"), _("Save only")};
    const int max = PREVIEW_MODE_COUNT - 1;

    if (event == RG_DIALOG_PREV && --gui.show_preview < 0)
        gui.show_preview = max;
    if (event == RG_DIALOG_NEXT && ++gui.show_preview > max)
        gui.show_preview = 0;

    gui.show_preview %= PREVIEW_MODE_COUNT;

    if (event == RG_DIALOG_PREV || event == RG_DIALOG_NEXT)
    {
        gui_clear_cover_cache();
        gui_set_preview(gui_get_current_tab(), NULL);
        if (gui.browse)
        {
            // Ugly hack otherwise gui_load_preview will abort...
            rg_input_wait_for_key(RG_KEY_ALL, false, 1000);
            gui.joystick = 0;
            if ((gui.color_theme % RG_COUNT(gui.themes)) != 3)
                gui_prefetch_carousel(gui_get_current_tab(), 1);
            else
                gui_load_preview(gui_get_current_tab());
        }
        return RG_DIALOG_REDRAW;
    }

    strcpy(option->value, modes[gui.show_preview]);
    return RG_DIALOG_VOID;
}

static rg_gui_event_t color_theme_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    int max = RG_COUNT(gui.themes) - 1;

    if (event == RG_DIALOG_PREV && --gui.color_theme < 0)
        gui.color_theme = max;
    if (event == RG_DIALOG_NEXT && ++gui.color_theme > max)
        gui.color_theme = 0;

    gui.color_theme %= RG_COUNT(gui.themes);
    gui.theme = &gui.themes[gui.color_theme];

    if (event == RG_DIALOG_PREV || event == RG_DIALOG_NEXT)
        return RG_DIALOG_REDRAW;

    strcpy(option->value, gui_get_theme_label(gui.color_theme));
    return RG_DIALOG_VOID;
}

static rg_gui_event_t startup_app_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    const char *modes[] = {_("Last game"), _("Launcher")};
    int max = 1;

    if (event == RG_DIALOG_PREV && --gui.startup_mode < 0)
        gui.startup_mode = max;
    if (event == RG_DIALOG_NEXT && ++gui.startup_mode > max)
        gui.startup_mode = 0;

    strcpy(option->value, modes[gui.startup_mode % (max + 1)]);
    return RG_DIALOG_VOID;
}

#ifdef RG_ENABLE_NETWORKING
static rg_gui_event_t updater_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    if (rg_network_get_info().state != RG_NETWORK_CONNECTED)
    {
        option->flags = RG_DIALOG_FLAG_DISABLED;
        return RG_DIALOG_VOID;
    }
    if (event == RG_DIALOG_ENTER)
    {
        updater_show_dialog();
        return RG_DIALOG_REDRAW;
    }
    return RG_DIALOG_VOID;
}

static rg_gui_event_t webui_switch_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    bool enabled = rg_settings_get_number(NS_APP, SETTING_WEBUI, 0);
    if (event == RG_DIALOG_PREV || event == RG_DIALOG_NEXT || event == RG_DIALOG_ENTER)
    {
        enabled = !enabled;
        webui_stop();
        if (enabled)
            webui_start();
        rg_settings_set_number(NS_APP, SETTING_WEBUI, enabled);
    }
    strcpy(option->value, enabled ? _("On") : _("Off"));
    return RG_DIALOG_VOID;
}
#endif

static rg_gui_event_t prebuild_cache_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    if (event == RG_DIALOG_ENTER)
    {
        rg_input_wait_for_key(RG_KEY_ANY, false, 1000);
        #ifdef RG_ENABLE_NETWORKING
        webui_stop();
        #endif
        crc_cache_prebuild();
    }
    return RG_DIALOG_VOID;
}

static uint32_t ble_dialog_tick_cb(void)
{
    ble_companion_process_ui_requests();

    ble_power_action_t pwr = ble_companion_consume_power();
    if (pwr == BLE_POWER_SLEEP)
        rg_system_sleep();
    else if (pwr == BLE_POWER_REBOOT)
        rg_system_restart();
    else if (pwr == BLE_POWER_OFF)
        rg_system_shutdown();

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
    return ble_key;
}

static tab_t *ensure_visible_home_tab(tab_t *tab)
{
    if (gui.browse || gui_is_tab_visible_home(tab))
        return tab;
    for (size_t i = 0; i < gui.tabs_count; ++i)
    {
        if (gui_is_tab_visible_home(gui.tabs[i]))
            return gui_set_current_tab((int)i);
    }
    return tab;
}

static rg_gui_event_t battery_pct_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    if (event == RG_DIALOG_PREV || event == RG_DIALOG_NEXT || event == RG_DIALOG_ENTER)
    {
        rg_gui_set_show_battery_pct(!rg_gui_get_show_battery_pct());
        return RG_DIALOG_REDRAW;
    }
    strcpy(option->value, rg_gui_get_show_battery_pct() ? _("On") : _("Off"));
    return RG_DIALOG_VOID;
}

static rg_gui_event_t hide_empty_home_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    if (event == RG_DIALOG_PREV || event == RG_DIALOG_NEXT || event == RG_DIALOG_ENTER)
    {
        gui.hide_empty_home = !gui.hide_empty_home;
        return RG_DIALOG_REDRAW;
    }
    strcpy(option->value, gui.hide_empty_home ? _("Yes") : _("No"));
    return RG_DIALOG_VOID;
}

static rg_gui_event_t hide_empty_lists_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    if (event == RG_DIALOG_PREV || event == RG_DIALOG_NEXT || event == RG_DIALOG_ENTER)
    {
        gui.hide_empty_lists = !gui.hide_empty_lists;
        return RG_DIALOG_REDRAW;
    }
    strcpy(option->value, gui.hide_empty_lists ? _("Yes") : _("No"));
    return RG_DIALOG_VOID;
}

static void retro_loop(void)
{
    tab_t *tab = NULL;
    int64_t next_repeat = 0;
    int64_t next_idle_event = 0;
    int repeats = 0;
    uint32_t last_change_seq = rg_input_get_change_seq();
    int joystick, prev_joystick;
    int change_tab = 0;
    int browse_last = -1;
    bool redraw_pending = true;
    bool first_frame_drawn = false;
    bool usb_was_connected = false;
    bool usb_prompt_dismissed = false;
    rg_bt_state_t bt_last_state = rg_system_get_bt_state();
    int64_t usb_prompt_after = rg_system_timer() + 400000;

#ifdef RG_ENABLE_NETWORKING
    rg_network_init();
    if (rg_settings_get_number(NS_APP, SETTING_WEBUI, true))
        webui_start();
#endif

    if (!gui_get_current_tab())
        gui.selected_tab = 0;
    tab = gui_set_current_tab(gui.selected_tab);
    if (gui.browse && tab && (strcasecmp(tab->name, "settings") == 0 || (gui.hide_empty_lists && tab->empty)))
        gui.browse = false;
    tab = ensure_visible_home_tab(tab);

    while (true)
    {
        // At the moment the HTTP server has absolute priority because it may change UI elements.
        // It's also risky to let the user do file accesses at the same time (thread safety, SPI, etc)...
        if (gui.http_lock)
        {
            rg_gui_draw_message(_("HTTP Server Busy..."));
            redraw_pending = true;
            rg_task_delay(100);
            continue;
        }

        // Thread-safe BLE v2.1 UI requests (set_settings / favorite_set)
        ble_companion_process_ui_requests();

        prev_joystick = gui.joystick;
        joystick = 0;

        uint32_t cur_change_seq = rg_input_get_change_seq();
        uint32_t raw_joy = rg_input_read_gamepad() & ~(RG_KEY_VOL_UP | RG_KEY_VOL_DOWN);
        gui.joystick = raw_joy;

        if (raw_joy)
        {
            if (prev_joystick != raw_joy || cur_change_seq != last_change_seq)
            {
                joystick = raw_joy;
                repeats = 0;
                next_repeat = rg_system_timer() + 360000;
                last_change_seq = cur_change_seq;
            }
            else if (rg_system_timer() >= next_repeat)
            {
                joystick = raw_joy;
                if (repeats < 12)
                    repeats++;
                int64_t interval = 320000 / (repeats + 1);
                if (interval < 70000)
                    interval = 70000;
                next_repeat = rg_system_timer() + interval;
            }
        }
        else
        {
            repeats = 0;
            next_repeat = 0;
            last_change_seq = cur_change_seq;
        }

        // Virtual remote control taps injected via BLE v2.1 "input" command
        uint32_t ble_key = ble_companion_consume_keys();
        if (ble_key)
        {
            if (ble_key & (RG_KEY_VOL_UP | RG_KEY_VOL_DOWN))
            {
                int vol = rg_audio_get_volume() + ((ble_key & RG_KEY_VOL_UP) ? 5 : -5);
                if (vol < 0) vol = 0;
                if (vol > 100) vol = 100;
                rg_audio_set_volume(vol);
                rg_display_show_volume(vol);
                redraw_pending = true;
            }
            else
            {
                joystick |= ble_key;
            }
        }

        if (joystick & (RG_KEY_MENU|RG_KEY_OPTION))
        {
            if (joystick == RG_KEY_MENU)
                rg_gui_about_menu();
            else
                rg_gui_options_menu();

            gui_update_theme();
            gui_save_config();
            rg_settings_commit();
            repeats = 0;
            next_repeat = 0;
            last_change_seq = rg_input_get_change_seq();
            redraw_pending = true;
        }

        int64_t start_time = rg_system_timer();

        if (!tab->enabled && !change_tab)
        {
            change_tab = 1;
        }

        if (change_tab || gui.browse != browse_last)
        {
            if (change_tab)
            {
                gui_search_clear(tab);
                gui_event(TAB_LEAVE, tab);
                tab = gui_set_current_tab(gui.selected_tab + change_tab);
                for (int tabs = gui.tabs_count;
                     (!tab->enabled ||
                      (gui.browse && (strcasecmp(tab->name, "settings") == 0 || (gui.hide_empty_lists && tab->empty))) ||
                      (!gui.browse && gui.hide_empty_home && tab->empty)) && --tabs > 0;)
                {
                    tab = gui_set_current_tab(gui.selected_tab + change_tab);
                }
                change_tab = 0;
            }

            if (gui.browse)
            {
                if (!tab->initialized)
                {
                    gui_redraw();
                    gui_init_tab(tab);
                }
                gui_event(TAB_ENTER, tab);
            }

            browse_last = gui.browse;
            redraw_pending = true;
        }

        if (gui.browse)
        {
            bool astro_theme = (gui.color_theme % RG_COUNT(gui.themes)) != 3;
            if (joystick == RG_KEY_L) {
                change_tab = -1;
            }
            else if (joystick == RG_KEY_R) {
                change_tab = 1;
            }
            else if (joystick == RG_KEY_SELECT) {
                if (gui_get_selected_item(tab) != NULL)
                    gui_event(TAB_OPTIONS, tab);
                redraw_pending = true;
            }
            else if (joystick == RG_KEY_START) {
                rg_gui_options_menu();
                gui_update_theme();
                gui_save_config();
                rg_settings_commit();
                repeats = 0;
                next_repeat = 0;
                last_change_seq = rg_input_get_change_seq();
                redraw_pending = true;
            }
            else if (joystick == RG_KEY_X && astro_theme) {
                gui_search_prompt(tab);
                gui.idle_counter = 0;
                next_idle_event = rg_system_timer() + 15000;
                repeats = 0;
                next_repeat = 0;
                last_change_seq = rg_input_get_change_seq();
                redraw_pending = true;
            }
            else if (joystick == RG_KEY_UP) {
                gui_scroll_view(tab, SCROLL_LINE, -1);
                redraw_pending = true;
            }
            else if (joystick == RG_KEY_DOWN) {
                gui_scroll_view(tab, SCROLL_LINE, 1);
                redraw_pending = true;
            }
            else if (joystick == RG_KEY_LEFT) {
                gui_scroll_view(tab, SCROLL_PAGE, -1);
                redraw_pending = true;
            }
            else if (joystick == RG_KEY_RIGHT) {
                gui_scroll_view(tab, SCROLL_PAGE, 1);
                redraw_pending = true;
            }
            else if (joystick == RG_KEY_A) {
                if (gui_get_selected_item(tab) != NULL)
                    gui_event(TAB_ACTION, tab);
                redraw_pending = true;
            }
            else if (joystick == RG_KEY_B) {
                if (gui.search_query[0] != 0)
                    gui_search_clear(tab);
                else if (tab->navpath)
                    gui_event(TAB_BACK, tab);
                else
                    gui.browse = false;
                redraw_pending = true;
            }
        }
        else
        {
            if (joystick == RG_KEY_UP || joystick == RG_KEY_LEFT || joystick == RG_KEY_L) {
                tab = gui_move_tab_grid(-1);
                if (repeats == 0)
                    gui_animate_home_wheel(-1);
                else
                    redraw_pending = true;
            }
            else if (joystick == RG_KEY_DOWN || joystick == RG_KEY_RIGHT || joystick == RG_KEY_R) {
                tab = gui_move_tab_grid(1);
                if (repeats == 0)
                    gui_animate_home_wheel(1);
                else
                    redraw_pending = true;
            }
            else if (joystick == RG_KEY_START) {
                rg_gui_options_menu();
                gui_update_theme();
                gui_save_config();
                rg_settings_commit();
                repeats = 0;
                next_repeat = 0;
                last_change_seq = rg_input_get_change_seq();
                redraw_pending = true;
            }
            else if (joystick == RG_KEY_A) {
                if (tab && strcasecmp(tab->name, "settings") == 0)
                {
                    rg_gui_options_menu();
                    gui_update_theme();
                    gui_save_config();
                    rg_settings_commit();
                    repeats = 0;
                    next_repeat = 0;
                    last_change_seq = rg_input_get_change_seq();
                    redraw_pending = true;
                }
                else if (tab && tab->empty)
                {
                    rg_haptic_play_effect(RG_HAPTIC_EFFECT_BUMP);
                }
                else
                {
                    gui.browse = true;
                }
            }
        }

        if (rg_display_volume_osd_needs_redraw())
            redraw_pending = true;

        rg_bt_state_t bt_now = rg_system_get_bt_state();
        if (bt_now != bt_last_state)
        {
            bt_last_state = bt_now;
            redraw_pending = true;
        }

        static bool bat_last_present = false, bat_last_charging = false, bat_last_alert = false;
        static int bat_last_pct = -1;
        rg_battery_t bat_now = rg_input_read_battery();
        int bat_pct = (int)(bat_now.level + 0.5f);
        bool bat_alert = bat_now.low_alert || bat_now.critical_alert;
        if (bat_now.present != bat_last_present || bat_now.charging != bat_last_charging ||
            bat_alert != bat_last_alert || bat_pct != bat_last_pct)
        {
            bat_last_present = bat_now.present;
            bat_last_charging = bat_now.charging;
            bat_last_alert = bat_alert;
            bat_last_pct = bat_pct;
            redraw_pending = true;
        }

        if (ble_companion_consume_dirty())
        {
            gui_invalidate();
            browse_last = -1;
            tab = gui_get_current_tab();
            redraw_pending = true;
        }

        if (ble_companion_consume_redraw())
        {
            tab = ensure_visible_home_tab(tab);
            redraw_pending = true;
        }

        ble_power_action_t pwr = ble_companion_consume_power();
        if (pwr == BLE_POWER_SLEEP)
            rg_system_sleep();
        else if (pwr == BLE_POWER_REBOOT)
            rg_system_restart();
        else if (pwr == BLE_POWER_OFF)
            rg_system_shutdown();

        ble_launch_req_t launch_req = {0};
        if (ble_companion_consume_launch(&launch_req))
        {
            retro_file_t lfile = {0};
            if (application_path_to_file(launch_req.path, &lfile) && lfile.app)
            {
                int flags = (gui.startup_mode ? RG_BOOT_ONCE : 0);
                if (launch_req.resume && launch_req.slot >= 0 && launch_req.slot <= 3)
                {
                    flags |= RG_BOOT_RESUME;
                    flags |= (launch_req.slot << 4) & RG_BOOT_SLOT_MASK;
                }
                bookmark_add(BOOK_TYPE_RECENT, &lfile);
                gui_save_config();
                rg_settings_commit();
                rg_system_switch_app(lfile.app->partition, lfile.app->short_name, launch_req.path, flags);
            }
        }

        bool usb_now = rg_system_usb_data_connected();
        if (usb_now != usb_was_connected)
        {
            usb_was_connected = usb_now;
            if (!usb_now)
                usb_prompt_dismissed = false;
            redraw_pending = true;
        }

        if (redraw_pending)
        {
            tab = ensure_visible_home_tab(tab);
            redraw_pending = false;
            gui_redraw();
            first_frame_drawn = true;
        }

        if (first_frame_drawn && usb_now && !usb_prompt_dismissed && rg_system_timer() >= usb_prompt_after)
        {
            bool changed = usb_msc_prompt_and_run();
            usb_prompt_dismissed = true;
            usb_was_connected = rg_system_usb_data_connected();
            if (changed)
            {
                gui_invalidate();
                browse_last = -1;
                tab = gui_get_current_tab();
            }
            repeats = 0;
            next_repeat = 0;
            last_change_seq = rg_input_get_change_seq();
            redraw_pending = true;
            gui_redraw();
        }

        rg_system_tick(rg_system_timer() - start_time);

        bool in_astro_browse = gui.browse && ((gui.color_theme % RG_COUNT(gui.themes)) != 3);
        if ((gui.joystick|joystick) & RG_KEY_ANY)
        {
            gui.idle_counter = 0;
            next_idle_event = rg_system_timer() + (in_astro_browse ? 15000 : 100000);
        }
        else if (rg_system_timer() >= next_idle_event)
        {
            gui.idle_counter++;
            gui.joystick = 0;
            prev_joystick = 0;
            if (in_astro_browse && gui.idle_counter >= 1 && gui.idle_counter <= 5)
            {
                if (gui_prefetch_carousel(tab, (int)gui.idle_counter))
                    redraw_pending = true;
                next_idle_event = rg_system_timer() + (gui.idle_counter < 5 ? 15000 : 100000);
            }
            else
            {
                gui_event(TAB_IDLE, tab);
                next_idle_event = rg_system_timer() + 100000;
                if (gui.idle_counter % 10 == 1)
                    redraw_pending = true;
            }
        }
        else if (gui.idle_counter)
        {
            rg_task_delay(10);
        }
    }
}

static void try_migrate(void)
{
    // A handful of retro-go versions used the weird /odroid/*.txt to store books. Let's move them!
    if (rg_settings_get_number(NS_GLOBAL, "Migration", 0) < 1290)
    {
    #ifdef RG_TARGET_ODROID_GO
        rg_storage_mkdir(RG_BASE_PATH_CONFIG);
        rename(RG_STORAGE_ROOT "/odroid/favorite.txt", RG_BASE_PATH_CONFIG "/favorite.txt");
        rename(RG_STORAGE_ROOT "/odroid/recent.txt", RG_BASE_PATH_CONFIG "/recent.txt");
    #endif
        rg_settings_set_number(NS_GLOBAL, "Migration", 1290);
        rg_settings_commit();
    }

    // Some of our save formats have diverged and cause issue when they're shared with Go-Play
    if (rg_settings_get_number(NS_GLOBAL, "Migration", 0) < 1390)
    {
    #ifdef RG_TARGET_ODROID_GO
        if (rg_storage_exists(RG_STORAGE_ROOT "/odroid/data"))
            rg_gui_alert("Save path changed in 1.32",
                "Save format is no longer fully compatible with Go-Play and can cause corruption.\n\n"
                "Please copy the contents of:\n /odroid/data\nto\n /retro-go/saves.");
    #endif
        rg_settings_set_number(NS_GLOBAL, "Migration", 1390);
        rg_settings_commit();
    }

    if (rg_settings_get_number(NS_GLOBAL, "Migration", 0) < 1440)
    {
        // Bit order and default value of the indicators has changed in 1.44, reset it
        rg_settings_set_number(NS_GLOBAL, "Indicators", (1 << RG_INDICATOR_POWER_LOW));
        rg_settings_set_number(NS_GLOBAL, "Migration", 1440);
        rg_settings_commit();
    }

    if (rg_settings_get_number(NS_GLOBAL, "Migration", 0) < 1450)
    {
        // Switch existing configs to the new native Astro 8-bit arcade pixel font (RG_FONT_ASTRO_8BIT = 7)
        rg_gui_set_font(7);
        rg_settings_set_number(NS_GLOBAL, "Migration", 1450);
        rg_settings_commit();
    }

    if (rg_settings_get_number(NS_GLOBAL, "Migration", 0) < 1460)
    {
        // Prioritize real game cover artwork before save screenshots in carousel
        rg_settings_set_number("launcher", "ShowPreview", PREVIEW_MODE_COVER_SAVE);
        rg_settings_set_number(NS_GLOBAL, "Migration", 1460);
        rg_settings_commit();
    }

    if (rg_settings_get_number(NS_GLOBAL, "Migration", 0) < 1470)
    {
        // Switch existing configs to 100% French Astro-Go UI by default
        rg_gui_set_language_id(RG_LANG_FR);
        rg_settings_set_number(NS_GLOBAL, "Migration", 1470);
        rg_settings_commit();
    }
}

void event_handler(int event, void *arg)
{
    if (event == RG_EVENT_REDRAW)
        gui_redraw();
}

static rg_gui_event_t boot_anim_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    const char *modes[BOOT_ANIM_MODE_COUNT] = {_("Off"), _("Cold boot"), _("Always")};
    int mode = (int)boot_anim_get_mode();
    int prev = mode;

    if (event == RG_DIALOG_PREV && --mode < 0)
        mode = BOOT_ANIM_MODE_COUNT - 1;
    if (event == RG_DIALOG_NEXT && ++mode >= BOOT_ANIM_MODE_COUNT)
        mode = 0;

    if (mode != prev)
        boot_anim_set_mode((boot_anim_mode_t)mode);

    if (event == RG_DIALOG_ENTER)
    {
        boot_anim_play();
        return RG_DIALOG_REDRAW;
    }

    strcpy(option->value, modes[mode % BOOT_ANIM_MODE_COUNT]);
    return RG_DIALOG_VOID;
}

static rg_gui_event_t usb_msc_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    if (event == RG_DIALOG_ENTER)
    {
        if (usb_msc_run_session())
            gui_invalidate();
        return RG_DIALOG_REDRAW;
    }
    return RG_DIALOG_VOID;
}

static rg_gui_event_t interface_menu_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    if (event == RG_DIALOG_ENTER)
    {
        const rg_gui_option_t options[] = {
            {0, _("Color theme"),    "-",  RG_DIALOG_FLAG_NORMAL, &color_theme_cb},
            {0, _("Preview"),        "-",  RG_DIALOG_FLAG_NORMAL, &show_preview_cb},
            {0, _("Boot animation"),     "-",  RG_DIALOG_FLAG_NORMAL, &boot_anim_cb},
            {0, _("Hide consoles"),      "-",  RG_DIALOG_FLAG_NORMAL, &toggle_tabs_cb},
            {0, _("Hide empty (Home)"),  "-",  RG_DIALOG_FLAG_NORMAL, &hide_empty_home_cb},
            {0, _("Hide empty (Lists)"), "-",  RG_DIALOG_FLAG_NORMAL, &hide_empty_lists_cb},
            {0, _("Battery %"),          "-",  RG_DIALOG_FLAG_NORMAL, &battery_pct_cb},
            {0, _("Scroll mode"),        "-",  RG_DIALOG_FLAG_NORMAL, &scroll_mode_cb},
            {0, _("Start screen"),   "-",  RG_DIALOG_FLAG_NORMAL, &start_screen_cb},
            #ifdef RG_ENABLE_NETWORKING
            {0, _("File server"),    "-",  RG_DIALOG_FLAG_NORMAL, &webui_switch_cb},
            #endif
            {0, _("Startup app"),    "-",  RG_DIALOG_FLAG_NORMAL, &startup_app_cb},
            RG_DIALOG_END,
        };
        rg_gui_dialog(_("Display & Interface"), options, 0);
        gui_update_theme();
        gui_save_config();
        rg_settings_commit();
        return RG_DIALOG_REDRAW;
    }
    return RG_DIALOG_VOID;
}

static rg_gui_event_t bt_toggle_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    bool enabled = ble_companion_is_enabled();
    if (event == RG_DIALOG_PREV || event == RG_DIALOG_NEXT || event == RG_DIALOG_ENTER)
    {
        enabled = !enabled;
        ble_companion_set_enabled(enabled);
        return RG_DIALOG_UPDATE;
    }
    strcpy(option->value, enabled ? _("On") : _("Off"));
    return RG_DIALOG_VOID;
}

static rg_gui_event_t bt_status_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    (void)event;
    if (!ble_companion_is_enabled())
        strcpy(option->value, _("Disabled"));
    else if (ble_companion_is_connected())
        strcpy(option->value, _("Connected"));
    else
        strcpy(option->value, _("Discoverable"));
    return RG_DIALOG_VOID;
}

static rg_gui_event_t bt_mac_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    (void)event;
    ble_companion_get_mac_str(option->value, 31);
    return RG_DIALOG_VOID;
}

static rg_gui_event_t bt_menu_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    if (event == RG_DIALOG_ENTER)
    {
        const rg_gui_option_t options[] = {
            {0, _("Bluetooth"),   "-",                       RG_DIALOG_FLAG_NORMAL,  &bt_toggle_cb},
            RG_DIALOG_SEPARATOR,
            {0, _("Device name"), BLE_COMPANION_DEVICE_NAME, RG_DIALOG_FLAG_MESSAGE, NULL},
            {0, _("Status"),      "-",                       RG_DIALOG_FLAG_MESSAGE, &bt_status_cb},
            {0, _("BLE Address"), "-",                       RG_DIALOG_FLAG_MESSAGE, &bt_mac_cb},
            RG_DIALOG_END,
        };
        rg_gui_dialog(_("Bluetooth"), options, 0);
        return RG_DIALOG_REDRAW;
    }
    if (!ble_companion_is_enabled())
        strcpy(option->value, _("Off"));
    else if (ble_companion_is_connected())
        strcpy(option->value, _("Connected"));
    else
        strcpy(option->value, _("Discoverable"));
    return RG_DIALOG_VOID;
}

static void options_handler(rg_gui_option_t *dest)
{
    const rg_gui_option_t options[] = {
        {0, _("Bluetooth"),           "-",  RG_DIALOG_FLAG_NORMAL, &bt_menu_cb},
        {0, _("USB Drive Mode (SD)"), NULL, RG_DIALOG_FLAG_NORMAL, &usb_msc_cb},
        {0, _("Display & Interface"), NULL, RG_DIALOG_FLAG_NORMAL, &interface_menu_cb},
        RG_DIALOG_END,
    };
    memcpy(dest, options, sizeof(options));
}

static void about_handler(rg_gui_option_t *dest)
{
    *dest++ = (rg_gui_option_t){0, _("Build CRC cache"), NULL, RG_DIALOG_FLAG_NORMAL, &prebuild_cache_cb};
    #if defined(RG_ENABLE_NETWORKING) && RG_UPDATER_ENABLE
    *dest++ = (rg_gui_option_t){0, _("Check for updates"), NULL, RG_DIALOG_FLAG_NORMAL, &updater_cb};
    #endif
    *dest++ = (rg_gui_option_t)RG_DIALOG_END;
}

static bool screenshot_handler(const char *filename, int width, int height)
{
    return gui.surface ? rg_surface_save_image_file(gui.surface, filename, width, height) : false;
}

void app_main(void)
{
    const rg_handlers_t handlers = {
        .event = &event_handler,
        .options = &options_handler,
        .about = &about_handler,
        .screenshot = &screenshot_handler,
    };

    app = rg_system_init(32000, &handlers, NULL);
    app->configNs = "launcher";
    app->isLauncher = true;

    if (!rg_storage_ready())
    {
        rg_display_clear(C_SKY_BLUE);
        rg_gui_alert(_("SD Card Error"), _("Storage mount failed.\nMake sure the card is FAT32."));
    }
    else
    {
        rg_storage_mkdir(RG_BASE_PATH_CACHE);
        rg_storage_mkdir(RG_BASE_PATH_CONFIG);
        try_migrate();
    }

#ifdef ESP_PLATFORM
    // The launcher makes a lot of small allocations and it sometimes fills internal RAM, causing the SD Card driver to
    // stop working. Lowering CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL and manually using rg_alloc to do internal allocs when
    // needed is a better solution, but that would have to be done for every app. This is a good workaround for now.
    heap_caps_malloc_extmem_enable(1024);
#endif

    gui_init(app->isColdBoot);
    applications_init();
    bookmarks_init();
    gui_add_tab("settings", "Paramètres & Options", NULL, NULL);
    ble_companion_init();
    rg_gui_set_dialog_tick_cb(&ble_dialog_tick_cb);

    if (rg_storage_ready() && !rg_storage_exists(RG_BASE_PATH_CONFIG "/settings.json"))
        gui_save_config();

    boot_anim_mode_t bm = boot_anim_get_mode();
    if (bm == BOOT_ANIM_ALWAYS || (bm == BOOT_ANIM_COLD && app->isColdBoot))
        boot_anim_play();

    retro_loop();
}
