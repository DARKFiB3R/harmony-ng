#include "remote_ui.h"
#include "remote_ui_scroll.h"
#include "remote_input.h"
#include "remote_fb.h"
#include "remote_power.h"
#include "remote_config.h"
#include "remote_rf.h"
#include "harmony_version.h"
#include "remote_plugin_app.h"
#include "remote_radio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/reboot.h>
#include <sys/utsname.h>

static void set_touch_enabled(bool enable) {
    g_touch_enabled = enable;
    if (!g_touch_enabled)
        show_notice(tr(remote_keys_activities_devices() ? STR_NOTICE_NAV_MOVED : STR_NOTICE_NAV_DPAD), 4000);
    save_settings_conf();
}

static void set_gyro_enabled(bool enable) {
    g_gyro_enabled = enable;
    if (g_gyro_fd >= 0) init_gyro_interrupt();
}

static void cycle_touch_sensitivity(void) {
    g_touch_sensitivity++;
    if (g_touch_sensitivity > 3) g_touch_sensitivity = 1;
    save_settings_conf();
}

/* Restarts remote_ui in place, with an option for its next start or NULL */
static void restart_remote_ui(char *option) {
    remote_hardware_cleanup();
    usleep(250000);
    char *const args[] = { "/data/remote_ui", option, NULL };
    execv("/data/remote_ui", args);
    /* Fallback: exit with 143 so watchdog restarts remote_ui */
    exit(143);
}

static void apply_home_layout(int layout) {
    g_home_layout = layout;
    home_scroll_cancel();
    list_scroll_cancel();
    g_selected_activity = 0;
    home_select_running();
}

static void execute_remote_reboot(void) {
    /* The power source as it is now: a reboot on battery switches the remote off */
    bool docked = remote_on_external_power();
    show_notice(tr(docked ? STR_NOTICE_REBOOTING : STR_NOTICE_RESTARTING), 4000);
    render_screen();
    log_power_debug("[*] System reboot initiated from Settings (docked=%d)...\n", docked);
    sync();
    system("/data/remote_sync 2>/dev/null || /data/sync 2>/dev/null || true");

    if (docked) {
        remote_hardware_cleanup();
        system("touch /tmp/remote_stop 2>/dev/null || true; "
               "rm -f /data/reboot_counter 2>/dev/null || true; "
               "if [ -x /data/safe_reboot.sh ]; then (/data/safe_reboot.sh >/dev/null 2>&1 &); "
               "else killall -9 init.sh remote_watchdog.sh 2>/dev/null || true; "
               "sleep 1; "
               "mount -o remount,ro /cache 2>/dev/null || true; "
               "/data/remote_sync 2>/dev/null || sync 2>/dev/null || true; "
               "sleep 1; "
               "(/sbin/reboot -f 2>/dev/null || reboot -f 2>/dev/null || (sleep 1 && echo b > /proc/sysrq-trigger)) & fi");
        exit(0);
    } else {
        /* On battery, SoC hardware reset causes PMIC power-off. Restart runtime cleanly via execv. */
        restart_remote_ui(NULL);
    }
}

/* The remote's only reset is /data/factory_reset.sh (the tools copy the same script). It
 * deletes the settings, logs and SSH keys and reboots into the stock firmware. Without it
 * nothing is changed: the installers put it there. */
static void execute_remote_factory_reset(void) {
    if (access("/data/factory_reset.sh", R_OK) != 0) {
        show_notice(tr(STR_NOTICE_RESET_MISSING), 4000);
        render_screen();
        return;
    }
    /* On the Linux 6.18 system the reset first writes the stock kernel back; without that kept
     * copy the script refuses. Check before stopping the runtime, so a refusal does not leave the
     * remote with no UI (remote_ui is about to exit and the watchdog is killed too). */
    struct utsname u;
    /* the same check as the script: the copy must match its checksum, not only exist */
    if (uname(&u) == 0 && strncmp(u.release, "2.6.37", 6) != 0 &&
        system("K=/mnt/data/kernel6; s=$(cat $K/stock.uImage.md5 2>/dev/null); "
               "[ -n \"$s\" ] && [ \"$(md5sum < $K/stock.uImage 2>/dev/null | cut -d' ' -f1)\" = \"$s\" ]") != 0) {
        show_notice(tr(STR_NOTICE_NO_STOCK_KERNEL), 4000);
        render_screen();
        return;
    }
    show_notice(tr(STR_NOTICE_RESTORING), 6000);
    render_screen();
    system("if [ -x /data/init.sh ]; then /data/init.sh stop 2>/dev/null || true; fi; "
           "killall -9 init.sh remote_watchdog.sh 2>/dev/null || true; "
           "sh /data/factory_reset.sh --confirm &");
    sleep(1);
    exit(0);
}

/* Cancel, swipe and both hardware Back keys restore the same parent row.
 * The top-level page order belongs to the caller. */
bool settings_go_back(void) {
    if (g_settings_subview == SETTINGS_VIEW_CATEGORIES) return false;
    if (g_settings_subview == SETTINGS_VIEW_IR_LEARN) ui_ir_learn_close();
    int row;
    g_settings_subview = settings_parent(&row);
    if (g_settings_subview == SETTINGS_VIEW_CATEGORIES) g_selected_category = row;
    else g_selected_sub_item = row;
    g_factory_reset_stage = 0;
    g_suspend_countdown_start_ms = 0;
    return true;
}

/* Pages whose rows are remembered: not the pages of choices, which light the one in use, Learn
 * infrared or the two-button confirmation pages */
static bool crumb_page(settings_subview_t page) {
    return (int)page < SETTINGS_VIEW_COUNT && page != SETTINGS_VIEW_THEME_PICKER &&
           page != SETTINGS_VIEW_IR_LEARN && page != SETTINGS_VIEW_UPDATE &&
           page != SETTINGS_VIEW_FACTORY_RESET && page != SETTINGS_VIEW_REBOOT && page != SETTINGS_VIEW_SUSPEND &&
           page != SETTINGS_VIEW_RADIO && page != SETTINGS_VIEW_HOME_STYLE && page != SETTINGS_VIEW_HOME_GRID &&
           page != SETTINGS_VIEW_ACTIVITY_GRID && page != SETTINGS_VIEW_ROW_HEIGHT;
}

/* The row last chosen on a page, or -1 */
int settings_crumb(settings_subview_t page) {
    return crumb_page(page) ? g_settings_crumbs[page] - 1 : -1;
}

/* Remembers the chosen row. With Breadcrumbs on the trail survives a restart, so a
 * different row is saved; choosing the same row again writes nothing. */
static void settings_crumb_chosen(settings_subview_t page, int idx) {
    if (!crumb_page(page) || idx < 0 || idx > 100 || g_settings_crumbs[page] == idx + 1) return;
    g_settings_crumbs[page] = (signed char)(idx + 1);
    if (g_breadcrumbs) save_settings_conf();
}

/* settings_crumbs=a,b,... one number per page, the row + 1 */
void settings_crumbs_format(char *buf, size_t size) {
    size_t n = 0;
    if (size) buf[0] = 0;
    for (int i = 0; i < SETTINGS_VIEW_COUNT && n < size; i++)
        n += (size_t)snprintf(buf + n, size - n, i ? ",%d" : "%d", g_settings_crumbs[i]);
}

/* Reads what settings_crumbs_format() wrote. NULL, a short list (an older file with fewer
 * pages) or a damaged entry leaves the pages it doesn't cover with no trail. */
void settings_crumbs_parse(const char *s) {
    memset(g_settings_crumbs, 0, sizeof(g_settings_crumbs));
    for (int i = 0; i < SETTINGS_VIEW_COUNT && s && *s; i++) {
        char *end;
        long v = strtol(s, &end, 10);
        if (end == s) break;
        if (v >= 0 && v <= 100 && crumb_page((settings_subview_t)i)) g_settings_crumbs[i] = (signed char)v;
        s = *end == ',' ? end + 1 : end;
    }
}

void execute_settings_action(int idx) {
    settings_crumb_chosen(g_settings_subview, idx);
    if (g_settings_subview == SETTINGS_VIEW_CATEGORIES) {
        if (idx == SETTINGS_CATEGORY_APPS && idx < settings_category_count()) {
            g_selected_category = idx;
            ui_apps_open(); /* the picker over Settings; closing it comes back here */
        } else if (idx >= 0 && idx < SETTINGS_CATEGORY_APPS) {
            g_selected_category = idx;
            g_settings_subview = (settings_subview_t)(SETTINGS_VIEW_ACTIVITIES + idx);
            g_selected_sub_item = 0;
        }
        return;
    }

    if (g_settings_subview == SETTINGS_VIEW_ACTIVITIES) {
        switch (idx) {
            case 0:
                g_confirm_activity = !g_confirm_activity;
                save_settings_conf();
                break;
            case 1:
                remote_lang_cycle();
                save_settings_conf();
                show_notice(tr(STR_NOTICE_LANG_CHANGED), 2000);
                break;
            case 2:
                if (!g_rf_link_connected) {
                    show_notice(tr(STR_NOTICE_HUB_NOT_CONNECTED), 2500);
                } else {
                    rf_send_full_sync_request();
                    show_notice(tr(STR_NOTICE_SYNCING), 3000);
                }
                break;
            case 3:
                g_activity_order = g_activity_order == ACTIVITY_ORDER_MOST_USED ? ACTIVITY_ORDER_YOURS : ACTIVITY_ORDER_MOST_USED;
                pthread_mutex_lock(&g_render_mutex);
                if (g_has_hub_config) build_activity_list();
                g_selected_activity = 0;
                pthread_mutex_unlock(&g_render_mutex);
                save_settings_conf();
                break;
            case 4:
                g_numpad_enabled = !g_numpad_enabled;
                save_settings_conf();
                break;
            case 5:
                g_row_size = (g_row_size + 1) % ROW_SIZE_COUNT;
                save_settings_conf();
                break;
            case 6:
                pthread_mutex_lock(&g_render_mutex);
                g_activity_pages = !g_activity_pages;
                if (g_has_hub_config) build_activity_list();
                g_selected_activity = 0;
                pthread_mutex_unlock(&g_render_mutex);
                save_settings_conf();
                break;
            case 7:
                app_page_toggle();
                save_settings_conf();
                break;
            default: break;
        }
        return;
    }

    if (g_settings_subview == SETTINGS_VIEW_HOME_LAYOUT) {
        switch (idx) {
            case SETTINGS_HOME_LAYOUT:
                g_settings_subview = SETTINGS_VIEW_HOME_STYLE;
                g_selected_sub_item = g_home_layout;
                break;
            case SETTINGS_HOME_GRID:
                g_settings_subview = SETTINGS_VIEW_HOME_GRID;
                g_selected_sub_item = 0;
                for (int i = 0; i < UI_GRID_CHOICES; i++)
                    if (ui_grid_choices[i] == (g_home_grid ? g_home_grid : RF_GRID_2X3)) g_selected_sub_item = i;
                break;
            case SETTINGS_ACTIVITY_GRID:
                g_settings_subview = SETTINGS_VIEW_ACTIVITY_GRID;
                g_selected_sub_item = UI_GRID_CHOICES; /* the list */
                for (int i = 0; i < UI_GRID_CHOICES; i++)
                    if (ui_grid_choices[i] == activity_grid()) g_selected_sub_item = i;
                break;
            case SETTINGS_ROW_HEIGHT:
                g_settings_subview = SETTINGS_VIEW_ROW_HEIGHT;
                g_selected_sub_item = g_row_size;
                break;
            case SETTINGS_HOME_FOOTER:
                apply_home_footer((g_home_footer + 1) % RF_FOOTER_COUNT);
                save_settings_conf();
                break;
            default: break;
        }
        return;
    }

    if (g_settings_subview == SETTINGS_VIEW_HOME_STYLE || g_settings_subview == SETTINGS_VIEW_HOME_GRID ||
        g_settings_subview == SETTINGS_VIEW_ACTIVITY_GRID || g_settings_subview == SETTINGS_VIEW_ROW_HEIGHT) {
        if (idx < 0 || idx >= get_settings_sub_count()) return;
        switch (g_settings_subview) {
            case SETTINGS_VIEW_HOME_STYLE:
                apply_home_layout(idx);
                break;
            case SETTINGS_VIEW_HOME_GRID:
                g_home_grid = ui_grid_choices[idx];
                apply_home_layout(HOME_LAYOUT_GRID);
                break;
            case SETTINGS_VIEW_ACTIVITY_GRID:
                g_activity_grid = idx == UI_GRID_CHOICES ? RF_GRID_DEFAULT : ui_grid_choices[idx];
                list_scroll_cancel();
                break;
            case SETTINGS_VIEW_ROW_HEIGHT:
                g_row_size = idx;
                list_scroll_cancel();
                break;
            default:
                return;
        }
        save_settings_conf();
        settings_go_back();
        return;
    }

    if (g_settings_subview == SETTINGS_VIEW_TEXT_SIZE) {
        if (idx < 0 || idx >= get_settings_sub_count()) return;
        pthread_mutex_lock(&g_render_mutex); /* frees the scaled fonts the renderer may draw with */
        /* From the first choice here the two are separate */
        g_menu_font_size = idx ? (menu_font_size() + 1) % MENU_FONT_COUNT : menu_font_size();
        if (!idx) g_font_size = (g_font_size + 1) % 3;
        theme_apply_font_size(g_font_size);
        theme_select_fonts(g_current_view, false);
        pthread_mutex_unlock(&g_render_mutex);
        save_settings_conf();
        return;
    }

    if (g_settings_subview == SETTINGS_VIEW_DISPLAY) {
        switch (idx) {
            case SETTINGS_DISPLAY_BRIGHTNESS:
                g_brightness_val = (g_brightness_val % 5) + 1;
                set_backlight_level(g_brightness_val);
                save_settings_conf();
                break;
            case SETTINGS_DISPLAY_TIMEOUT:
                g_timeout_seconds = (g_timeout_seconds == 10) ? 15 :
                                    ((g_timeout_seconds == 15) ? 30 :
                                     ((g_timeout_seconds == 30) ? 60 :
                                      ((g_timeout_seconds == 60) ? 120 : 10)));
                save_settings_conf();
                break;
            case SETTINGS_DISPLAY_KEYS:
                g_btn_backlight_mode = (g_btn_backlight_mode + 1) % 3;
                update_btn_backlight(g_screen_on);
                save_settings_conf();
                break;
            case SETTINGS_DISPLAY_KEYS_LEVEL:
                g_btn_backlight_level = (g_btn_backlight_level % 5) + 1;
                update_btn_backlight(g_screen_on);
                save_settings_conf();
                break;
            case SETTINGS_DISPLAY_FONT:
                g_settings_subview = SETTINGS_VIEW_TEXT_SIZE;
                g_selected_sub_item = 0;
                break;
            case SETTINGS_DISPLAY_LAYOUT:
                g_settings_subview = SETTINGS_VIEW_HOME_LAYOUT;
                g_selected_sub_item = 0;
                break;
            case SETTINGS_DISPLAY_THEME:
                g_settings_subview = SETTINGS_VIEW_THEME_SCHEDULE;
                g_selected_sub_item = 0;
                break;
            case SETTINGS_DISPLAY_SNAP_ROWS:  /* applies to Original's footer grid from the next scroll */
                g_snap_rows = !g_snap_rows;
                save_settings_conf();
                break;
            default: break;
        }
        return;
    }

    if (g_settings_subview == SETTINGS_VIEW_THEME_PICKER) {
        const char *choice = settings_theme_choice(idx);
        if (!choice || !theme_available(choice)) return;
        int row = settings_theme_picker_row();
        if (row == SETTINGS_COLOUR) {
            g_theme_auto = false;
            apply_theme(choice);
        } else if (row == SETTINGS_DAY) {
            snprintf(g_theme_day, sizeof(g_theme_day), "%s", choice);
        } else {
            snprintf(g_theme_night, sizeof(g_theme_night), "%s", choice);
        }
        settings_go_back();
        theme_schedule_tick(time(NULL));
        save_settings_conf();
        g_screen_dirty = true;
        return;
    }

    if (g_settings_subview == SETTINGS_VIEW_THEME_SCHEDULE) {
        switch (idx) {
            case SETTINGS_COLOUR:
            case SETTINGS_DAY:
            case SETTINGS_NIGHT:
                settings_open_theme_picker(idx);
                return;
            case SETTINGS_AUTO:
                g_theme_auto = !g_theme_auto;
                if (!g_theme_auto) apply_theme(g_theme_manual);
                break;
            case SETTINGS_NIGHT_START:
                g_night_start_hour = (g_night_start_hour + 1) % 24;
                fb_set_blank(!g_screen_on);
                break;
            case SETTINGS_NIGHT_END:
                g_night_end_hour = (g_night_end_hour + 1) % 24;
                fb_set_blank(!g_screen_on);
                break;
            case SETTINGS_ICON_PRIORITY:
                pthread_mutex_lock(&g_render_mutex);
                g_prefer_theme_icons = !g_prefer_theme_icons;
                if (g_has_hub_config) build_activity_list();
                else load_activities();
                pthread_mutex_unlock(&g_render_mutex);
                break;
            default: return;
        }
        theme_schedule_tick(time(NULL));
        save_settings_conf();
        g_screen_dirty = true;
        return;
    }

    if (g_settings_subview == SETTINGS_VIEW_TOUCH) {
        switch (idx) {
            case 0:
                set_touch_enabled(!g_touch_enabled);
                save_settings_conf();
                break;
            case 1:
                g_cap_buttons_enabled = !g_cap_buttons_enabled;
                save_settings_conf();
                break;
            case 2:
                cycle_touch_sensitivity();
                save_settings_conf();
                break;
            case 3:
                /* OFF, 20, 40, 80 ms: each step gives one pulse of its length */
                g_haptic_ms = g_haptic_ms == 0 ? 20 : g_haptic_ms == 20 ? 40 : g_haptic_ms == 40 ? 80 : 0;
                save_settings_conf();
                remote_haptic_tap();
                break;
            case 4:
                if (g_theme.footer_navigation) g_original_home_activities = !g_original_home_activities;
                else g_home_key_activities = !g_home_key_activities;
                save_settings_conf();
                break;
            case 5:
                g_breadcrumbs = !g_breadcrumbs;
                save_settings_conf();
                break;
            default: break;
        }
        return;
    }

    if (g_settings_subview == SETTINGS_VIEW_POWER) {
        switch (idx) {
            case SETTINGS_POWER_TILT:
                set_gyro_enabled(!g_gyro_enabled);
                save_settings_conf();
                break;
            case SETTINGS_POWER_CLEAN_WAKE:   /* takes effect at the next blank (the screen is on while it is changed) */
                g_clean_wake = !g_clean_wake;
                save_settings_conf();
                break;
            case SETTINGS_POWER_STANDBY:
                if (g_deep_standby_min < 0) g_deep_standby_min = 15;
                else if (g_deep_standby_min == 15) g_deep_standby_min = 30;
                else if (g_deep_standby_min == 30) g_deep_standby_min = 60;
                else if (g_deep_standby_min == 60) g_deep_standby_min = 120;
                else if (g_deep_standby_min == 120) g_deep_standby_min = 240;
                else if (g_deep_standby_min == 240) g_deep_standby_min = 0;
                else g_deep_standby_min = -1;
                save_settings_conf();
                break;
            case SETTINGS_POWER_BATTERY: {
                read_remote_battery();
                char bat_msg[64];
                snprintf(bat_msg, sizeof(bat_msg), tr(STR_NOTICE_BATTERY_FMT),
                         g_battery_info.percent, g_battery_info.voltage_mv,
                         g_battery_info.charging ? tr(STR_BATTERY_CHG_SHORT) : tr(STR_BATTERY_DIS_SHORT));
                show_notice(bat_msg, 2000);
                break;
            }
            case SETTINGS_POWER_BATTERY_DISPLAY:
                g_battery_display = (g_battery_display + 1) % BATTERY_DISPLAY_COUNT;
                save_settings_conf();
                g_screen_dirty = true;
                break;
            case SETTINGS_POWER_SUSPEND_ITEM:
                g_settings_subview = SETTINGS_VIEW_SUSPEND;
                g_suspend_countdown_start_ms = get_monotonic_ms();
                g_selected_sub_item = 0;
                break;
            default: break;
        }
        return;
    }

    if (g_settings_subview == SETTINGS_VIEW_SYSTEM) {
        switch (idx) {
            case SETTINGS_SYSTEM_HUB:
                ui_open_pairing_screen();
                break;
            case SETTINGS_SYSTEM_DEBUG:
                if (g_debug_logging) {
                    log_remote_debug("[*] Debug logging disabled from Settings\n");
                    g_debug_logging = false;
                    save_settings_conf();
                    show_notice(tr(STR_NOTICE_DEBUG_OFF), 2000);
                } else {
                    g_debug_logging = true;
                    save_settings_conf();
                    log_remote_debug("[*] Debug logging enabled from Settings\n");
                    show_notice(tr(STR_NOTICE_DEBUG_ON), 2000);
                }
                break;
            case SETTINGS_SYSTEM_CLOCK:   /* the status bar clock and the night hours on the Theme page */
                g_clock_format = (g_clock_format + 1) % CLOCK_FORMAT_COUNT;
                save_settings_conf();
                g_screen_dirty = true;
                break;
            case SETTINGS_SYSTEM_IR_LEARN:
                ui_ir_learn_open(); /* a notice when this remote has no receiver it can use */
                break;
            case SETTINGS_SYSTEM_RADIO:
                if (!remote_radio_supported()) {
                    show_notice(tr(STR_RADIO_UNAVAILABLE), 3500);
                } else {
                    g_settings_subview = SETTINGS_VIEW_RADIO;
                    g_selected_sub_item = 0;
                }
                break;
            case SETTINGS_SYSTEM_REBOOT:
                g_settings_subview = SETTINGS_VIEW_REBOOT;
                g_selected_sub_item = 0;
                break;
            case SETTINGS_SYSTEM_RESET:
                g_settings_subview = SETTINGS_VIEW_FACTORY_RESET;
                g_factory_reset_stage = 0;
                g_selected_sub_item = 0;
                break;
            default: break;
        }
        return;
    }

    if (g_settings_subview == SETTINGS_VIEW_UPDATE) {
        switch (idx) {
            case 0:
                if (!g_rf_link_connected) {
                    show_notice(tr(STR_NOTICE_HUB_NOT_CONNECTED), 2500);
                } else {
                    read_remote_battery();
                    if (g_battery_info.percent < 40 && !g_battery_info.charging) {
                        show_notice(tr(STR_NOTICE_LOW_BATTERY_OTA), 3500);
                    } else {
                        rf_frame_t f;
                        uint8_t payload[25] = {0};
                        rf_build_frame(&f, g_remote_slot, RF_MSG_OTA_REQUEST, ++g_tx_seq, 0, payload, 4);
                        rf_send_frame(&f);
                        show_notice(tr(STR_NOTICE_REQUESTING_OTA), 3500);
                    }
                }
                break;
            case 1:
                if (!g_rf_link_connected) {
                    show_notice(tr(STR_NOTICE_HUB_NOT_CONNECTED), 2500);
                } else {
                    send_version_report_rf();
                    rf_send_sync_query();
                    show_notice(tr(STR_NOTICE_CHECKING_UPDATES), 2000);
                }
                break;
            default: break;
        }
        return;
    }

    if (g_settings_subview == SETTINGS_VIEW_IR_LEARN) {
        ui_ir_learn_action(idx);
        return;
    }

    if (g_settings_subview == SETTINGS_VIEW_SUSPEND) {
        if (idx == 0) {
            settings_go_back();
        } else if (idx == 1) {
            g_suspend_countdown_start_ms = 0;
            trigger_manual_suspend_to_ram();
            g_settings_subview = SETTINGS_VIEW_POWER;
            g_selected_sub_item = SETTINGS_POWER_SUSPEND_ITEM;
        }
        return;
    }

    if (g_settings_subview == SETTINGS_VIEW_RADIO) {
        if (idx == 0) {
            settings_go_back();
        } else if (idx == 1) {
            read_remote_battery();
            if (g_battery_info.percent < 40 && !g_battery_info.charging) {
                show_notice(tr(STR_NOTICE_LOW_BATTERY_OTA), 3500);
            } else {
                restart_remote_ui(remote_radio_is_fast() ? RADIO_STOCK_OPTION : RADIO_FAST_OPTION);
            }
        }
        return;
    }

    if (g_settings_subview == SETTINGS_VIEW_REBOOT) {
        if (idx == 0) {
            settings_go_back();
        } else if (idx == 1) {
            execute_remote_reboot();
        }
        return;
    }

    if (g_settings_subview == SETTINGS_VIEW_FACTORY_RESET) {
        if (idx == 0) {
            settings_go_back();
        } else if (idx == 1) {
            if (g_factory_reset_stage == 0) {
                ui_press_drop_tap();
                g_factory_reset_stage = 1;
                g_selected_sub_item = 0;
            } else {
                execute_remote_factory_reset();
            }
        }
        return;
    }
}
