#include "remote_picture.h"
#include "remote_input.h"
#include "remote_plugin_app.h"
#include "remote_fb.h"
#include "remote_power.h"
#include "remote_config.h"
#include "remote_rf.h"
#include "remote_ui.h"
#include "remote_i18n.h"
#include "remote_transition.h"
#include "remote_ui_scroll.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <linux/input.h>

uint16_t g_held_rf_code = 0;
static uint64_t s_held_rf_since_ms = 0;
static unsigned s_held_rf_ticks = 0;
pthread_mutex_t g_repeat_mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t g_repeat_cond = PTHREAD_COND_INITIALIZER;

bool remote_held_key_info(uint16_t *code_out, uint64_t *held_ms_out, unsigned *ticks_out) {
    uint16_t code;
    uint64_t since;
    unsigned ticks;
    pthread_mutex_lock(&g_repeat_mutex);
    code = g_held_rf_code;
    since = s_held_rf_since_ms;
    ticks = s_held_rf_ticks;
    pthread_mutex_unlock(&g_repeat_mutex);
    if (code == 0) return false;
    if (code_out) *code_out = code;
    if (held_ms_out) {
        uint64_t now = get_monotonic_ms();
        *held_ms_out = (since && now >= since) ? (now - since) : 0;
    }
    if (ticks_out) *ticks_out = ticks;
    return true;
}

bool remote_release_held_rf_key(int code) {
    uint16_t rf_code = linux_to_harmony_rf_key(code);
    if (rf_code == 0) return false;
    bool held = false;
    pthread_mutex_lock(&g_repeat_mutex);
    if (g_held_rf_code == rf_code) {
        g_held_rf_code = 0; /* stops the hold repeats */
        s_held_rf_since_ms = 0;
        s_held_rf_ticks = 0;
        held = true;
    }
    pthread_mutex_unlock(&g_repeat_mutex);
    if (held) {
        rf_send_button_event(rf_code, 0);
        g_screen_dirty = true;
    }
    return held;
}

const activity_trigger_btn_t *remote_key_trigger(uint16_t rf_code) {
    for (int t = 0; t < g_act_trigger_count; t++) {
        /* A Help or Sleep Timer key counts in its own activity; elsewhere the Hub maps the key */
        if ((g_act_triggers[t].atype == 0x04 || g_act_triggers[t].atype == RF_ATYPE_SLEEP_MENU ||
             g_act_triggers[t].atype == RF_ATYPE_NOW_PLAYING) &&
            strcmp(g_act_triggers[t].target_act_id, g_active_activity_id) != 0) continue;
        if ((g_act_triggers[t].rf_key_code != 0 && g_act_triggers[t].rf_key_code == rf_code) ||
            strcasecmp(g_act_triggers[t].button_name, rf_short_button_name(rf_code)) == 0) {
            return &g_act_triggers[t];
        }
    }
    return NULL;
}

static uint16_t s_suppressed_up_code = 0;

/* activity: the key acts on activities (a trigger), so the browsed device's confirm keys do not count */
static bool confirm_rf_key_if_needed(uint16_t rf_code, bool activity) {
    if (!(activity ? rf_activity_key_requires_confirm(rf_code) : rf_key_requires_confirm(rf_code))) return true;
    uint64_t now = get_monotonic_ms();
    if (g_confirm_pending_rf_code == (int)rf_code && now < g_confirm_pending_rf_deadline_ms) {
        g_confirm_pending_rf_code = 0;
        g_confirm_pending_rf_deadline_ms = 0;
        show_notice(NULL, 0);
        return true;
    }
    g_confirm_pending_rf_code = (int)rf_code;
    g_confirm_pending_rf_deadline_ms = now + 4000;
    s_suppressed_up_code = rf_code;
    show_notice(tr(STR_PRESS_AGAIN_TO_CONFIRM), 4000);
    render_screen();
    return false;
}

/* Off while no activity runs: the first press arms, a second press of the same key (or OK) within
 * 4 s confirms, whatever the key's own confirm rule */
static bool confirm_off_resend(uint16_t rf_code) {
    uint64_t now = get_monotonic_ms();
    if (g_confirm_pending_rf_code == (int)rf_code && now < g_confirm_pending_rf_deadline_ms) {
        g_confirm_pending_rf_code = 0;
        g_confirm_pending_rf_deadline_ms = 0;
        show_notice(NULL, 0);
        return true;
    }
    g_confirm_pending_rf_code = (int)rf_code;
    g_confirm_pending_rf_deadline_ms = now + 4000;
    s_suppressed_up_code = rf_code;
    show_notice(tr(STR_PRESS_AGAIN_TO_RESEND_OFF), 4000);
    render_screen();
    return false;
}

/* The name the switch screen gets for a key's activity, one its list leaves out too */
static const char *switch_target_name(const char *id) {
    const rf_activity_t *act = strcmp(id, "-1") ? rf_activity_by_id(id) : NULL;
    return act ? act->name : "PowerOff";
}

void remote_key_trigger_press(const activity_trigger_btn_t *trig, uint16_t rf_code) {
    if (trig->atype == 0x04) {
        ui_help_start();
        g_screen_dirty = true;
        return;
    }
    if (trig->atype == RF_ATYPE_SLEEP_MENU) {
        ui_sleep_open();
        g_screen_dirty = true;
        return;
    }
    if (trig->atype == RF_ATYPE_NOW_PLAYING) {
        ui_now_playing_open();
        g_screen_dirty = true;
        return;
    }
    const char *target_id = trig->atype == 0x03 ? "-1" : trig->target_act_id;
    if (strcmp(g_active_activity_id, target_id) == 0) {
        if (strcmp(target_id, "-1") == 0) {
            /* Off while off (#534): a second press within 4 s asks the Hub to send the power
             * offs again (a missed infrared power off can be retried) */
            if (confirm_off_resend(rf_code)) trigger_power_off_resend();
            return;
        }
        show_notice(tr(STR_NOTICE_ALREADY_ACTIVE), 2000);
        g_screen_dirty = true;
        return;
    }

    if (!confirm_rf_key_if_needed(rf_code, true)) return;

    trigger_activity_switch(target_id, switch_target_name(target_id));
}

bool remote_key_down(uint16_t rf_code) {
    const activity_trigger_btn_t *trig = remote_key_trigger(rf_code);
    if (trig) {
        remote_key_trigger_press(trig, rf_code);
        return false;
    }
    if (!confirm_rf_key_if_needed(rf_code, false)) return false;
    s_suppressed_up_code = 0;
    rf_send_button_event(rf_code, 1);
    pthread_mutex_lock(&g_repeat_mutex);
    g_held_rf_code = rf_code;
    s_held_rf_since_ms = get_monotonic_ms();
    s_held_rf_ticks = 0;
    pthread_cond_signal(&g_repeat_cond);
    pthread_mutex_unlock(&g_repeat_mutex);
    return true;
}

void remote_key_up(uint16_t rf_code) {
    if (s_suppressed_up_code == rf_code) {
        s_suppressed_up_code = 0;
        return;
    }
    pthread_mutex_lock(&g_repeat_mutex);
    if (g_held_rf_code == rf_code) {
        g_held_rf_code = 0;
        s_held_rf_since_ms = 0;
        s_held_rf_ticks = 0;
    }
    pthread_mutex_unlock(&g_repeat_mutex);
    rf_send_button_event(rf_code, 0);
    g_screen_dirty = true;
}

void remote_key_tap(uint16_t rf_code) {
    const activity_trigger_btn_t *trig = remote_key_trigger(rf_code);
    if (trig) {
        remote_key_trigger_press(trig, rf_code);
        return;
    }
    if (!confirm_rf_key_if_needed(rf_code, false)) return;
    /* The key goes down and up at once: the Hub sends the command once and repeats nothing */
    rf_send_button_event(rf_code, 1);
    rf_send_button_event(rf_code, 0);
}

#define KEY_HELD_AWAKE_MAX_MS (5 * 60 * 1000)
/* A held key's hold frames end after this, in every power state: a key jammed in a cushion
 * must not have the Hub repeat volume up for as long as it stays awake */
#define KEY_REPEAT_MAX_MS (60 * 1000)

/* EVIOCGKEY throws away the key events still unread on the descriptor it is asked on (evdev, Linux
 * 3.11 and later). The thread that sends an app's data to the Hub asks every 10 ms while a key is
 * down. Asked on the descriptor the main loop reads, that swallowed a release the busy loop had not
 * read yet: the key then counted as held until the next key, with a hold frame every 300 ms for up to
 * a minute. So the state is asked on a second descriptor of the same device, which no one reads. */
static int key_state_fd(int fd) {
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    static struct { int of, fd; } s[2] = { { -1, -1 }, { -1, -1 } }; /* the hard keys, the touch device */
    static bool logged;
    int state = -1;
    pthread_mutex_lock(&lock);
    for (int i = 0; i < 2 && state < 0; i++) {
        if (s[i].of != fd && s[i].of >= 0) continue;
        if (s[i].fd < 0) {
            char path[32];
            snprintf(path, sizeof(path), "/proc/self/fd/%d", fd);
            s[i].fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
            s[i].of = s[i].fd >= 0 ? fd : -1;
            if (s[i].fd < 0 && !logged) {
                printf("[-] Key state: no second descriptor of fd %d: %s, its keys count as not pressed\n", fd, strerror(errno));
                logged = true;
            }
        }
        state = s[i].fd;
        break;
    }
    pthread_mutex_unlock(&lock);
    return state;
}

static bool fd_keys_down(int fd, int only_a, int only_b) {
    if (fd < 0) return false;
    fd = key_state_fd(fd);
    if (fd < 0) return false;
    unsigned char bits[KEY_MAX / 8 + 1];
    memset(bits, 0, sizeof(bits));
    if (ioctl(fd, EVIOCGKEY(sizeof(bits)), bits) < 0) return false;
    if (only_a >= 0) return (bits[only_a / 8] & (1 << (only_a % 8))) || (bits[only_b / 8] & (1 << (only_b % 8)));
    for (size_t i = 0; i < sizeof(bits); i++)
        if (bits[i]) return true;
    return false;
}

static uint64_t s_held_since_ms; /* 0: no key down at the last look */

void remote_key_held_reset(void) {
    s_held_since_ms = 0;
}

bool remote_hard_key_down(int code) {
    return fd_keys_down(g_btn_fd, code, code);
}

bool remote_key_held(void) {
    /* The touch device also reports BTN_TOUCH: only its two capacitive keys count */
    bool down = fd_keys_down(g_btn_fd, -1, -1) || fd_keys_down(g_touch_fd, 102, 364);
    uint64_t now = get_monotonic_ms();
    if (!down) {
        s_held_since_ms = 0;
        return false;
    }
    if (s_held_since_ms == 0) s_held_since_ms = now;
    return now - s_held_since_ms <= KEY_HELD_AWAKE_MAX_MS;
}

/* Whether the press of key that began at since_ms still holds it. A second press of the same key is
 * another press: with the code alone, fast presses of Volume Up looked like one held key. */
static bool same_press_held(uint16_t key, uint64_t since_ms, bool tick) {
    pthread_mutex_lock(&g_repeat_mutex);
    bool same = g_held_rf_code == key && s_held_rf_since_ms == since_ms;
    if (same && tick) s_held_rf_ticks++;
    pthread_mutex_unlock(&g_repeat_mutex);
    return same;
}

void *key_repeat_thread(void *arg) {
    (void)arg;
    while (g_running) {
        pthread_mutex_lock(&g_repeat_mutex);
        while (g_held_rf_code == 0 && g_running) {
            pthread_cond_wait(&g_repeat_cond, &g_repeat_mutex);
        }
        if (!g_running) {
            pthread_mutex_unlock(&g_repeat_mutex);
            break;
        }
        uint16_t key = g_held_rf_code;
        uint64_t since = s_held_rf_since_ms;
        pthread_mutex_unlock(&g_repeat_mutex);

        /* The hold is the Hub's sign that the key is still down: the first KEY_HOLD_FIRST_MS after
         * the press, then every KEY_HOLD_REPEAT_MS. The Hub repeats a held infrared command by itself
         * and only needs these to go on; a command that runs once per hold runs at this rate.
         * Counted from this press: the thread may still have slept through the one before it. */
        uint64_t slept = get_monotonic_ms() - since;
        if (slept < KEY_HOLD_FIRST_MS) usleep((useconds_t)(KEY_HOLD_FIRST_MS - slept) * 1000);

        uint64_t held_since = get_monotonic_ms();
        while (g_running && same_press_held(key, since, false)) {
            if (get_monotonic_ms() - held_since > KEY_REPEAT_MAX_MS) {
                printf("[!] Key 0x%04X held for %d s: no more hold frames until it is released\n",
                       key, KEY_REPEAT_MAX_MS / 1000);
                /* wait for the release (or another key) without sending */
                while (g_running && same_press_held(key, since, false)) usleep(KEY_HOLD_INTERVAL_MS * 1000);
                break;
            }
            if (!same_press_held(key, since, true)) break;
            g_screen_dirty = true;
            rf_send_button_event(key, 2);
            usleep(KEY_HOLD_REPEAT_MS * 1000);
        }
    }
    return NULL;
}

/* The Synaptics Clearpad reports the touches and the capacitive Home / Favorites keys.
 * Pass 1 looks for it by name as the stock UI does (luadraws scans event0..4): the remote also
 * registers a "TPS6507x Touchscreen" that never reports anything, so a loose "touch" match on
 * the first pass could open the wrong device and leave touch and both keys dead. */
int find_touchscreen_fd(void) {
    const char *candidates[] = {
        "/dev/input/event2",
        "/dev/input/event3",
        "/dev/input/touchscreen0",
        "/dev/input/event1",
        "/dev/input/event0",
        "/dev/input/event4"
    };
    for (int pass = 0; pass < 2; pass++) {
        for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++) {
            int fd = open(candidates[i], O_RDONLY | O_NONBLOCK | O_CLOEXEC);
            if (fd < 0) continue;
            char name[128] = {0};
            if (ioctl(fd, EVIOCGNAME(sizeof(name)), name) >= 0) {
                bool clearpad = strstr(name, "Clearpad") || strstr(name, "clearpad");
                bool touch = strstr(name, "touch") || strstr(name, "Touch");
                if (clearpad || (pass == 1 && touch && !strstr(name, "TPS6507x"))) {
                    printf("[+] Discovered touchscreen at %s: %s (fd=%d)\n", candidates[i], name, fd);
                    return fd;
                }
            }
            close(fd);
        }
    }
    return open(TOUCH_EVENT_DEV, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
}

/* The Vibration setting gives a pulse where a press has no feel of its own: an on-screen button
 * that sends a command (an activity, a device or activity command) and the two capacitive keys
 * below the display. Menus, swipes and the hard keys give none, except when a long press fires:
 * the Hub recognises it and says so (RF_MSG_KEY_FEEDBACK, remote_rf_sync.c).
 *
 * The DRV2605 driver takes a command byte: 3 drives the motor for the next two bytes in ms
 * (little endian, real-time playback at full scale), which the driver stops with a timer, so
 * the write returns at once. Its effect library commands (1, 2) do not move this remote's
 * LRA motor. */
#define HAPTIC_CMD_TIMED 3

void remote_haptic_tap(void) {
    if (g_haptic_ms <= 0) return;
    int fd = open(HAPTIC_DEV, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return;
    const uint8_t cmd[3] = { HAPTIC_CMD_TIMED, (uint8_t)(g_haptic_ms & 0xFF), (uint8_t)((g_haptic_ms >> 8) & 0xFF) };
    if (write(fd, cmd, sizeof(cmd)) != (ssize_t)sizeof(cmd)) { /* no motor: nothing to do */ }
    close(fd);
}

static void tile_clear(void) {
    g_confirm_pending_rf_code = 0;
    g_confirm_pending_rf_deadline_ms = 0;
    show_notice(NULL, 0);
}

static void tile_off(bool from_ok) {
    uint64_t now = get_monotonic_ms();
    bool pending = power_tile_pending(now);
    tile_clear();
    if (g_current_view != VIEW_ACTIVITIES || !g_theme.footer_navigation ||
        !remote_activity_running() || (from_ok && !pending)) return;
    if (!pending && rf_activity_key_requires_confirm(linux_to_harmony_rf_key(116))) {
        power_tile_arm(now + 4000);
        g_confirm_by_key = false; /* only a tap arms it */
        show_notice(tr(STR_TAP_AGAIN_TO_CONFIRM), 4000);
        render_screen();
        return;
    }
    trigger_activity_switch("-1", "PowerOff");
}

static bool stock_power_hit(int idx, int x, int y) {
    /* Only the footer List draws the running row's power icon; Grid and Carousel tiles have none. */
    if (!home_scrolls_continuously() || home_layout_is_grid()) return false;
    int top = UI_CONTENT_Y + (idx - activity_list_first()) * STOCK_ROW_PITCH - list_scroll_offset();
    if (spacious_list())
        return x >= 0 && x < STOCK_POWER_W && y >= UI_CONTENT_Y && y < STOCK_FOOTER_Y &&
               y >= top && y < top + STOCK_ROW_PITCH;
    top += STOCK_ICON_TOP;
    return x >= STOCK_ICON_X && x < STOCK_ICON_X + STOCK_ICON_SIZE &&
           y >= UI_CONTENT_Y && y < STOCK_FOOTER_Y && y >= top && y < top + STOCK_ICON_SIZE;
}

static void touch_key_fire(uint8_t key_idx, uint8_t stage);

void handle_screen_touch_tap(int x, int y) {
    reset_idle_timer();
    if (!g_screen_on) {
        fb_set_blank(false);
        render_screen();
        return;
    }
    if (!g_touch_enabled) return;
    if (g_is_switching_activity || g_is_syncing_config || g_is_ota_updating) return;

    printf("[*] Touch tap: screen x=%d, y=%d (down at %d, %d)\n", x, y, g_touch_down_x, g_touch_down_y);

    int h_thresh = (g_touch_sensitivity == 1) ? 48 : ((g_touch_sensitivity == 3) ? 28 : 38);
    int v_thresh = (g_touch_sensitivity == 1) ? 36 : ((g_touch_sensitivity == 3) ? 22 : 28);
    int tap_slop = touch_tap_slop();

    int dx = x - g_touch_down_x;
    int dy = y - g_touch_down_y;
    bool is_tap = (abs(dx) <= tap_slop && abs(dy) <= tap_slop);

    if (ui_charging_page_dismiss()) return;
    if (ui_key_hint_dismiss()) return;
    if (ui_link_panel_dismiss()) return;
    if (ui_help_active()) {
        if (is_tap) ui_help_handle_tap(x, y);
        return;
    }
    if (ui_apps_active()) {
        if (is_tap) ui_apps_handle_tap(x, y);
        return;
    }
    if (ui_now_playing_active()) {
        if (is_tap) ui_now_playing_tap(x, y);
        else if (ui_now_playing_touch_up(x, y)) {
            /* seek completed */
        } else if (dx >= h_thresh && dx >= (abs(dy) * 3 / 2)) {
            ui_now_playing_close();
            render_screen();
        }
        return;
    }
    if (ui_sleep_active()) {
        if (is_tap) ui_sleep_handle_tap(x, y);
        else if (dx >= h_thresh && dx >= (abs(dy) * 3 / 2)) { /* left to right goes back, as elsewhere */
            ui_sleep_close();
            render_screen();
        }
        return;
    }
    if (g_menu_open) {
        if (is_tap) ui_menu_handle_tap(x, y);
        else { ui_menu_close(); render_screen(); }
        return;
    }

    if (is_tap && y < UI_CONTENT_Y) {
        header_layout_t l;
        pthread_mutex_lock(&g_render_mutex); /* measures text with the theme fonts, which a theme change frees */
        header_layout(&l);
        pthread_mutex_unlock(&g_render_mutex);
        bool compact = spacious_list() && ui_footer_visible();
        if (g_theme.title_left && g_current_view == VIEW_SETTINGS &&
            g_settings_subview != SETTINGS_VIEW_CATEGORIES && x < ui_header_title_end(&l)) {
            if (g_touch_down_y < UI_CONTENT_Y && ui_go_back()) render_screen(); /* the title is the way back */
        } else if (!ui_footer_visible() && x < HDR_GEAR_W) {
            ui_menu_open();
            render_screen();
        } else if (g_theme.title_left && x < ui_header_title_end(&l)) {
            /* the title: nothing to open */
        } else if (((!compact || (x >= l.link_x - 4 && (l.badge_x < 0 || y >= HDR_BADGE_Y))) &&
                    x < l.link_x + l.link_w + (l.badge_x < 0 ? SEND_DOT_RESERVE + 3 : 4)) || /* the send light too */
                   (l.badge_x >= 0 && y >= HDR_BADGE_Y && x < l.badge_x + l.badge_w + 3)) {
            g_link_panel_open = true;
            render_screen();
        } else if (l.update_x >= 0 && y >= HDR_STATUS_Y - 3 && x >= l.update_x - 4 && x < l.update_x + l.update_w + 4) {
            printf("[*] Touch tap on update badge -> jump to UPDATE & SYNC\n");
            g_current_view = VIEW_SETTINGS;
            g_settings_subview = SETTINGS_VIEW_UPDATE;
            g_selected_sub_item = 0;
            render_screen();
        }
        return;
    }

    if (g_theme.footer_navigation && is_tap && stock_footer_tap(x, y)) {
        render_screen();
        return;
    }
    /* Left to right goes back along the primary pages, right to left advances
     * (activities, or their Watch and Music pages -> commands -> number pad -> favorites -> device browser -> settings) */
    if (!is_tap && abs(dx) >= h_thresh && abs(dx) >= (abs(dy) * 3 / 2) && y < FB_HEIGHT) {
        if (dx > 0 && ui_go_back()) render_screen();
        else if (dx < 0 && activity_swipe_order()) {
            if (ui_go_forward()) render_screen();
        } else if (dx < 0) {
            bool changed = false;
            if (g_theme.footer_navigation && g_current_view != VIEW_NOT_PAIRED) {
                /* Original uses the footer and menu for pages beyond the keypad. */
                if (g_current_view == VIEW_ACTIVITIES) changed = home_next_page() || app_page_open() || ui_open_running_activity();
                else if (g_current_view == VIEW_APP) changed = ui_open_running_activity();
                else if (g_current_view == VIEW_DEVICES) changed = numpad_open();
                /* but the device list, where that is home */
                if (!changed && home_lists_nothing() &&
                    (g_current_view == VIEW_APP || g_current_view == VIEW_DEVICES || g_current_view == VIEW_NUMPAD)) {
                    open_device_browser();
                    changed = true;
                }
            } else if (g_current_view == VIEW_ACTIVITIES) {
                if (!home_next_page() && !app_page_open() && !ui_open_running_activity()) {
                    open_device_browser();
                }
                changed = true;
            } else if (g_current_view == VIEW_APP) {
                if (!ui_open_running_activity()) open_device_browser();
                changed = true;
            } else if (g_current_view == VIEW_DEVICES) {
                if (!numpad_open() && !favorites_open()) open_device_browser();
                changed = true;
            } else if (g_current_view == VIEW_NUMPAD) {
                if (!favorites_open()) open_device_browser();
                changed = true;
            } else if (g_current_view == VIEW_FAVORITES) {
                open_device_browser();
                changed = true;
            } else if ((g_current_view == VIEW_DEVICE_BROWSER && !device_browser_in_sub()) ||
                       g_current_view == VIEW_NOT_PAIRED) {
                g_current_view = VIEW_SETTINGS;
                g_settings_subview = SETTINGS_VIEW_CATEGORIES;
                g_selected_sub_item = 0;
                changed = true;
            }
            if (changed) {
                transition_hint_forward();
                render_screen();
            }
        }
        return;
    }

    if (!is_tap && abs(dy) >= v_thresh && abs(dy) >= (abs(dx) * 3 / 2)) {
        if (g_current_view == VIEW_SETTINGS) ui_local_key_used();
        if (g_current_view == VIEW_SETTINGS && g_settings_subview == SETTINGS_VIEW_THEME_PICKER) {
            int first = (g_selected_sub_item / SETTINGS_PICKER_PAGE + (dy < 0 ? 1 : -1)) * SETTINGS_PICKER_PAGE;
            if (first >= 0 && first < get_settings_sub_count()) {
                g_selected_sub_item = first;
                render_screen();
            }
            return;
        }
        if (dy < 0) {
            printf("[*] Swipe Up (dy=%d) -> next page\n", dy);
            if (g_current_view == VIEW_ACTIVITIES) {
                int page_size = activity_page_size();
                int cur_page = activity_list_pos() / page_size, first = activity_list_first();
                if ((cur_page + 1) * page_size < activity_list_count()) g_selected_activity = first + (cur_page + 1) * page_size;
                else if (activity_list_count() > 0) g_selected_activity = first + activity_list_count() - 1;
            } else if (g_current_view == VIEW_SETTINGS) {
                if (g_settings_subview == SETTINGS_VIEW_CATEGORIES) {
                    g_selected_category = (g_selected_category + 1) % settings_category_count();
                } else {
                    int count = get_settings_sub_count();
                    if (count > 0) g_selected_sub_item = (g_selected_sub_item + 1) % count;
                }
            } else if (g_current_view == VIEW_PAIRING) {
                g_selected_pair_opt = (g_selected_pair_opt + 1) % pair_opt_count();
            }
        } else {
            printf("[*] Swipe Down (dy=%d) -> prev page\n", dy);
            if (g_current_view == VIEW_ACTIVITIES) {
                int page_size = activity_page_size();
                int cur_page = activity_list_pos() / page_size, first = activity_list_first();
                if (cur_page > 0) g_selected_activity = first + (cur_page - 1) * page_size;
                else g_selected_activity = first;
            } else if (g_current_view == VIEW_SETTINGS) {
                if (g_settings_subview == SETTINGS_VIEW_CATEGORIES) {
                    g_selected_category = (g_selected_category + settings_category_count() - 1) % settings_category_count();
                } else {
                    int count = get_settings_sub_count();
                    if (count > 0) g_selected_sub_item = (g_selected_sub_item + count - 1) % count;
                }
            } else if (g_current_view == VIEW_PAIRING) {
                g_selected_pair_opt = (g_selected_pair_opt + pair_opt_count() - 1) % pair_opt_count();
            }
        }
        render_screen();
        return;
    }

    /* Capacitive Activities and Devices keys below the display, on remotes that report them as touch.
     * With the capacitive keys off they do nothing, no pulse either, as on the key device
     * (handle_navigation_key()) */
    if (y >= FB_HEIGHT) {
        if (!g_cap_buttons_enabled) return;
        remote_haptic_tap();
        g_confirm_pending_rf_code = 0;
        if (!is_remote_paired()) {
            /* Guard 7: unpaired touch key opens Not paired page (which names pairing keys). */
            g_current_view = VIEW_NOT_PAIRED;
            render_screen();
            return;
        }
        touch_key_fire(x < FB_WIDTH / 2 ? RF_TOUCH_KEY_STAR : RF_TOUCH_KEY_HOME, RF_TOUCH_STAGE_SHORT);
        return;
    }

    if (!is_tap) return;

    /* A finger rolling off the gear or first command must not go Back. */
    if (y >= UI_CONTENT_Y && y < SETTINGS_LIST_Y &&
        ((g_current_view == VIEW_SETTINGS && !g_theme.title_left && g_settings_subview != SETTINGS_VIEW_CATEGORIES) ||
         (g_current_view == VIEW_DEVICE_BROWSER && device_browser_in_sub()))) {
        if (g_touch_down_y < UI_CONTENT_Y || g_touch_down_y >= SETTINGS_LIST_Y) return;
        if (ui_go_back())
            render_screen();
        return;
    }

    if (g_current_view == VIEW_ACTIVITIES) {
        /* On the running activity's carousel card, a device row opens that device's commands */
        int dev = home_card_device_at(y);
        if (dev >= 0) {
            open_device_from_card(dev);
            render_screen();
            return;
        }
        int idx = home_activity_at(x, y);
        if (idx >= 0) {
            g_selected_activity = idx;
            printf("[*] Touch selected Activity: %s (id=%s)\n", g_activities[idx].name, g_activities[idx].id);
            remote_haptic_tap();
            /* Both ends of the tap must be inside the running activity's icon. */
            if (g_theme.footer_navigation && !strcmp(g_active_activity_id, g_activities[idx].id) &&
                stock_power_hit(idx, x, y) && stock_power_hit(idx, g_touch_down_x, g_touch_down_y)) {
                g_confirm_pending_idx = -1;
                g_confirm_restart = false;
                tile_off(false);
                return;
            }
            if (g_confirm_pending_rf_code == CONFIRM_TILE_OFF) tile_clear();
            /* held: the tap ends at release, so the press length is known here */
            bool long_press = g_touch_down_ms > 0 && get_monotonic_ms() - g_touch_down_ms >= TILE_LONG_PRESS_MS;
            request_activity_tap(idx, long_press);
            return;
        }
    } else if (g_current_view == VIEW_DEVICE_BROWSER) {
        int row = list_item_at(x, y);
        if (row >= 0) {
            device_browser_activate_at(row, x);
            render_screen();
        }
        return;
    } else if (receiver_strip_hit(x, y) && receiver_strip_hit(g_touch_down_x, g_touch_down_y)) {
        if (np_has_session()) {
            remote_haptic_tap();
            ui_now_playing_open();
            render_screen();
            return;
        }
        for (int i = 0; i < g_rf_device_count; i++) {
            if (!receiver_row_is(g_rf_devices[i].id)) continue;
            remote_haptic_tap();
            open_device_from_card(i);
            render_screen();
            break;
        }
        return;
    } else if (g_current_view == VIEW_DEVICES) {
        int row = list_item_at(x, y);
        if (row >= 0) {
            g_selected_device_cmd = row;
            remote_haptic_tap();
            execute_active_dev_cmd(row);
            render_screen();
        } else if (get_active_dev_cmd_count() <= 0) {
            /* The hero card: a device row opens that device's commands */
            const rf_activity_t *act = rf_activity_by_id(g_active_activity_id);
            int dev = act ? activity_card_device_at(act, activity_screen_bottom(), y) : -1;
            if (dev >= 0) {
                open_device_from_card(dev);
                render_screen();
            } else if (np_has_session() && y >= UI_CONTENT_Y) {
                remote_haptic_tap();
                ui_now_playing_open();
                render_screen();
            }
        }
        return;
    } else if (g_current_view == VIEW_NUMPAD) {
        int key = numpad_key_at(x, y);
        if (key >= 0) {
            remote_haptic_tap();
            numpad_press(key);
            render_screen();
        }
        return;
    } else if (g_current_view == VIEW_FAVORITES) {
        int item = list_item_at(x, y);
        if (item >= 0) {
            remote_haptic_tap();
            favorites_press(item);
            render_screen();
        }
        return;
    } else if (g_current_view == VIEW_SETTINGS) {
        /* The rows as the page draws them (settings_item_at) */
        int i = settings_item_at(x, y);
        if (i >= 0) {
            if (g_settings_subview == SETTINGS_VIEW_CATEGORIES) g_selected_category = i;
            else g_selected_sub_item = i;
            execute_settings_action(i);
            render_screen();
            return;
        }
    } else if (g_current_view == VIEW_PAIRING) {
        for (int i = 0; i < pair_opt_count(); i++) {
            int cy = pair_opt_y(i);
            if (y >= cy && y < cy + PAIR_ACTION_H) {
                g_selected_pair_opt = i;
                execute_pairing_menu_opt(i);
                return;
            }
        }
    } else if (g_current_view == VIEW_NOT_PAIRED) {
        if (y >= 190 && y <= 265 && x >= 16 && x <= FB_WIDTH - 16) {
            printf("[*] Touch tap 'PAIR TO HUB' -> switch to VIEW_PAIRING\n");
            ui_open_pairing_screen();
            render_screen();
            return;
        }
    }
}

static void nav_step(int code);
static void touch_key_default(uint8_t key_idx);
static void home_hub_release(void);
static uint64_t s_home_down_ms = 0;
/* Home is down and the Hub handles it: the Hub gets its holds and its release, and times the press */
static uint64_t s_home_hub_down_ms = 0;
static uint64_t s_home_hub_hold_ms = 0; /* the next hold frame */
static uint64_t s_tk_fetch_ms = 0;      /* the next RF_MSG_FETCH for the answer to a touch key */
static bool s_home_long_fired = false;
static uint64_t s_tk_dbl_deadline_ms[RF_TOUCH_KEY_COUNT] = { 0, 0 };
static bool s_tk_dbl_pending[RF_TOUCH_KEY_COUNT] = { false, false };
static pthread_mutex_t s_tk_wait_lock = PTHREAD_MUTEX_INITIALIZER;
static bool s_tk_hub_waiting = false;
static uint8_t s_tk_hub_key = 0;
static uint8_t s_tk_hub_seq = 0;
static uint64_t s_tk_hub_deadline_ms = 0;
static uint64_t s_tk_late_drop_until_ms = 0;

void handle_navigation_key(int code, int value) {
    if (value == 1 && g_cap_buttons_enabled && (code == 102 || code == 364)) remote_haptic_tap();
    if (value == 1) { /* the Activities and Devices keys leave Help, the Sleep Timer and an app */
        ui_help_close();
        ui_sleep_close();
        ui_apps_close();
        remote_picture_close();
        remote_plugin_app_leave();
    }
    if (code == 364 && value == 0) {
        bool short_press = g_act_key_down_ms > 0 && !g_act_key_long_fired;
        g_act_key_down_ms = 0;
        if (!short_press || !g_cap_buttons_enabled) return;
        if (g_is_switching_activity || g_is_syncing_config || g_is_ota_updating) return;
        if (!is_remote_paired()) {
            /* Guard 7: unpaired touch key opens Not paired page (which names pairing keys). */
            ui_menu_close();
            g_current_view = VIEW_NOT_PAIRED;
            render_screen();
            return;
        }
        printf("[*] Capacitive key pressed: Star/Activities (code=364)\n");
        touch_key_entry_t e;
        if (remote_touch_keys_lookup(RF_TOUCH_KEY_STAR, g_active_activity_id, &e) &&
            !e.hub_handled && e.stages[RF_TOUCH_STAGE_DOUBLE].action != RF_TK_NONE) {
            uint64_t now = get_monotonic_ms();
            if (s_tk_dbl_pending[RF_TOUCH_KEY_STAR] && now <= s_tk_dbl_deadline_ms[RF_TOUCH_KEY_STAR]) {
                s_tk_dbl_pending[RF_TOUCH_KEY_STAR] = false;
                touch_key_fire(RF_TOUCH_KEY_STAR, RF_TOUCH_STAGE_DOUBLE);
            } else {
                uint16_t dms = e.double_ms ? e.double_ms : TOUCH_KEY_DEFAULT_DOUBLE_MS;
                s_tk_dbl_pending[RF_TOUCH_KEY_STAR] = true;
                s_tk_dbl_deadline_ms[RF_TOUCH_KEY_STAR] = now + dms;
            }
            return;
        }
        touch_key_fire(RF_TOUCH_KEY_STAR, RF_TOUCH_STAGE_SHORT);
        return;
    }
    if (code == 102 && value == 0) {
        home_hub_release();
        if (s_home_down_ms == 0) return;
        bool short_press = !s_home_long_fired;
        s_home_down_ms = 0;
        s_home_long_fired = false;
        if (!short_press || !g_cap_buttons_enabled) return;
        if (g_is_switching_activity || g_is_syncing_config || g_is_ota_updating) return;
        touch_key_entry_t e;
        if (remote_touch_keys_lookup(RF_TOUCH_KEY_HOME, g_active_activity_id, &e) &&
            !e.hub_handled && e.stages[RF_TOUCH_STAGE_DOUBLE].action != RF_TK_NONE) {
            uint64_t now = get_monotonic_ms();
            if (s_tk_dbl_pending[RF_TOUCH_KEY_HOME] && now <= s_tk_dbl_deadline_ms[RF_TOUCH_KEY_HOME]) {
                s_tk_dbl_pending[RF_TOUCH_KEY_HOME] = false;
                touch_key_fire(RF_TOUCH_KEY_HOME, RF_TOUCH_STAGE_DOUBLE);
            } else {
                uint16_t dms = e.double_ms ? e.double_ms : TOUCH_KEY_DEFAULT_DOUBLE_MS;
                s_tk_dbl_pending[RF_TOUCH_KEY_HOME] = true;
                s_tk_dbl_deadline_ms[RF_TOUCH_KEY_HOME] = now + dms;
            }
            return;
        }
        touch_key_fire(RF_TOUCH_KEY_HOME, RF_TOUCH_STAGE_SHORT);
        return;
    }
    if (value != 1 && value != 2) return;
    reset_idle_timer();

    if (g_confirm_pending_idx >= 0 || g_confirm_pending_rf_code != 0 || g_confirm_pending_btn_idx >= 0 || unpair_prompt_open()) {
        if (code == 158 || code == 202 || code == 149 || code == 203 || (g_cap_buttons_enabled && (code == 364 || code == 102))) {
            printf("[*] Confirm cancelled by back/nav key (code=%d)\n", code);
            g_confirm_pending_idx = -1;
            g_confirm_pending_deadline_ms = 0;
            g_confirm_restart = false;
            g_confirm_pending_rf_code = 0;
            g_confirm_pending_rf_deadline_ms = 0;
            g_confirm_pending_btn_ctype = 0;
            g_confirm_pending_btn_idx = -1;
            g_confirm_pending_btn_deadline_ms = 0;
            if (unpair_prompt_open()) {
                g_selected_pair_opt = 0;
                g_unpair_step = UNPAIR_OFF;
            }
            show_notice(NULL, 0);
            render_screen();
            return;
        }
    }

    /* Activities key: a short press opens the home screen when released; holding it for
       ACT_KEY_LONG_MS opens the menu (the main loop watches the hold) */
    if (code == 364) {
        if (!g_cap_buttons_enabled) return;
        if (value == 1) {
            if (ui_charging_page_dismiss() || ui_key_hint_dismiss()) return;
            g_act_key_down_ms = get_monotonic_ms();
            g_act_key_long_fired = false;
        }
        return;
    }
    if (code == 102) {
        if (!g_cap_buttons_enabled || value != 1) return;
        if (ui_charging_page_dismiss() || ui_key_hint_dismiss()) return;
        if (g_is_switching_activity || g_is_syncing_config || g_is_ota_updating) return;
        if (!is_remote_paired()) {
            ui_menu_close();
            g_current_view = VIEW_NOT_PAIRED;
            render_screen();
            return;
        }
        touch_key_entry_t e;
        bool bound = remote_touch_keys_lookup(RF_TOUCH_KEY_HOME, g_active_activity_id, &e);
        if (bound && e.hub_handled) {
            s_home_hub_down_ms = get_monotonic_ms();
            s_home_hub_hold_ms = s_home_hub_down_ms + KEY_HOLD_FIRST_MS;
        } else if (bound && (e.stages[RF_TOUCH_STAGE_LONG].action != RF_TK_NONE ||
                             e.stages[RF_TOUCH_STAGE_DOUBLE].action != RF_TK_NONE)) {
            s_home_down_ms = get_monotonic_ms();
            s_home_long_fired = false;
            return;
        }
        touch_key_fire(RF_TOUCH_KEY_HOME, RF_TOUCH_STAGE_SHORT);
        return;
    }

    if (g_is_switching_activity || g_is_syncing_config || g_is_ota_updating) return;

    if (!nav_keys_active() && g_touch_enabled && !nav_keys_local_view()) {
        return;
    }

    ui_local_key_used();
    g_nav_key_input = true;
    nav_step(code);
    g_nav_key_input = false;
}

/* One step of the screen's key navigation (the old Physical Button Nav codes: 78 up, 74 down,
 * 149 and 202 the previous tab, 203 the next, 148 select, 158 back) */
static void nav_step(int code) {
    switch (code) {
        case 78:  /* KEY_KPPLUS (RockerUp) */
            if (g_current_view == VIEW_DEVICES) {
                int count = get_active_dev_cmd_count();
                if (count > 0) g_selected_device_cmd = (g_selected_device_cmd > 0) ? g_selected_device_cmd - 1 : count - 1;
                list_scroll_reveal(get_monotonic_ms());
            } else if (g_current_view == VIEW_ACTIVITIES) {
                int count = activity_list_count(), pos = activity_list_pos(), old_page = pos / activity_page_size();
                if (count > 0) g_selected_activity = activity_list_first() + (pos > 0 ? pos - 1 : count - 1);
                if (home_scrolls_continuously()) list_scroll_reveal(get_monotonic_ms());
                else if (home_layout_is_carousel()) home_scroll_slide_from(old_page, get_monotonic_ms());
            } else if (g_current_view == VIEW_DEVICE_BROWSER) {
                device_browser_move(-1);
                list_scroll_reveal(get_monotonic_ms());
            } else if (g_current_view == VIEW_NUMPAD) {
                do { g_numpad_sel = (g_numpad_sel + NUMPAD_KEYS - 1) % NUMPAD_KEYS; }
                while(g_theme.telephone_keypad && (g_numpad_sel==9 || g_numpad_sel==11));
            } else if (g_current_view == VIEW_FAVORITES) {
                int count = get_active_btn_count(RF_CTYPE_FAVORITE);
                if (count > 0) g_fav_sel = (g_fav_sel > 0) ? g_fav_sel - 1 : count - 1;
                list_scroll_reveal(get_monotonic_ms());
            } else if (g_current_view == VIEW_SETTINGS) {
                if (g_settings_subview == SETTINGS_VIEW_CATEGORIES) {
                    g_selected_category = (g_selected_category + settings_category_count() - 1) % settings_category_count();
                } else {
                    int count = get_settings_sub_count();
                    if (count > 0) g_selected_sub_item = (g_selected_sub_item + count - 1) % count;
                }
                list_scroll_reveal(get_monotonic_ms());
            } else if (g_current_view == VIEW_PAIRING) {
                if (g_selected_pair_opt > 0) g_selected_pair_opt--;
                else g_selected_pair_opt = pair_opt_count() - 1;
            }
            render_screen();
            break;

        case 74:  /* KEY_KPMINUS (RockerDown) */
            if (g_current_view == VIEW_DEVICES) {
                int count = get_active_dev_cmd_count();
                if (count > 0) g_selected_device_cmd = (g_selected_device_cmd < count - 1) ? g_selected_device_cmd + 1 : 0;
                list_scroll_reveal(get_monotonic_ms());
            } else if (g_current_view == VIEW_ACTIVITIES) {
                int count = activity_list_count(), pos = activity_list_pos(), old_page = pos / activity_page_size();
                if (count > 0) g_selected_activity = activity_list_first() + (pos < count - 1 ? pos + 1 : 0);
                if (home_scrolls_continuously()) list_scroll_reveal(get_monotonic_ms());
                else if (home_layout_is_carousel()) home_scroll_slide_from(old_page, get_monotonic_ms());
            } else if (g_current_view == VIEW_DEVICE_BROWSER) {
                device_browser_move(1);
                list_scroll_reveal(get_monotonic_ms());
            } else if (g_current_view == VIEW_NUMPAD) {
                do { g_numpad_sel = (g_numpad_sel + 1) % NUMPAD_KEYS; }
                while(g_theme.telephone_keypad && (g_numpad_sel==9 || g_numpad_sel==11));
            } else if (g_current_view == VIEW_FAVORITES) {
                int count = get_active_btn_count(RF_CTYPE_FAVORITE);
                if (count > 0) g_fav_sel = (g_fav_sel < count - 1) ? g_fav_sel + 1 : 0;
                list_scroll_reveal(get_monotonic_ms());
            } else if (g_current_view == VIEW_SETTINGS) {
                if (g_settings_subview == SETTINGS_VIEW_CATEGORIES) {
                    g_selected_category = (g_selected_category + 1) % settings_category_count();
                } else {
                    int count = get_settings_sub_count();
                    if (count > 0) g_selected_sub_item = (g_selected_sub_item + 1) % count;
                }
                list_scroll_reveal(get_monotonic_ms());
            } else if (g_current_view == VIEW_PAIRING) {
                if (g_selected_pair_opt < pair_opt_count() - 1) g_selected_pair_opt++;
                else g_selected_pair_opt = 0;
            }
            render_screen();
            break;

        case 149: /* KEY_PROG2 (Prev Tab / Ha2) */
        case 202: /* KEY_PROG3 (Ha3 - identical to Ha2) */
            if ((g_current_view == VIEW_SETTINGS || g_current_view == VIEW_PAIRING) && g_settings_dirty) {
                g_settings_dirty = false;
            }
            if (!is_remote_paired()) {
                if (g_current_view == VIEW_PAIRING) {
                    g_current_view = VIEW_SETTINGS;
                    g_settings_subview = SETTINGS_VIEW_SYSTEM;
                    g_selected_sub_item = 0;
                } else if (g_current_view == VIEW_SETTINGS) {
                    if (g_settings_subview != SETTINGS_VIEW_CATEGORIES) {
                        ui_go_back();
                    } else {
                        g_current_view = VIEW_NOT_PAIRED;
                    }
                } else if (g_current_view == VIEW_NOT_PAIRED) {
                    g_current_view = VIEW_SETTINGS;
                    g_settings_subview = SETTINGS_VIEW_CATEGORIES;
                }
                render_screen();
                break;
            }
            /* with a custom swipe order, page back as a swipe does */
            if (activity_swipe_order() && remote_activity_running() && g_current_view != VIEW_ACTIVITIES &&
                g_current_view != VIEW_GESTURES && g_current_view != VIEW_PAIRING) {
                if (ui_go_back()) render_screen();
                break;
            }
            if (g_current_view == VIEW_DEVICE_BROWSER) {
                if (device_browser_in_sub()) {
                    device_browser_back();
                } else if (!favorites_open() && !numpad_open()) {
                    if (remote_activity_running()) {
                        g_current_view = VIEW_DEVICES;
                    } else if (app_page_open()) {
                    } else if (has_configured_activities()) {
                        g_current_view = VIEW_ACTIVITIES;
                        if (home_has_pages()) home_open_page(home_last_page());
                    } else {
                        g_current_view = VIEW_SETTINGS;
                        g_settings_subview = SETTINGS_VIEW_CATEGORIES;
                        g_selected_sub_item = 0;
                    }
                }
            } else if (g_current_view == VIEW_PAIRING) {
                g_current_view = VIEW_SETTINGS;
                g_settings_subview = SETTINGS_VIEW_SYSTEM;
                g_selected_sub_item = 0;
            } else if (g_current_view == VIEW_SETTINGS) {
                if (g_settings_subview != SETTINGS_VIEW_CATEGORIES) {
                    ui_go_back();
                } else {
                    open_device_browser();
                }
            } else if (g_current_view == VIEW_FAVORITES) {
                if (!numpad_open()) g_current_view = VIEW_DEVICES;
            } else if (g_current_view == VIEW_NUMPAD || g_current_view == VIEW_GESTURES) {
                /* the gesture screen is pulled up from the activity's commands: back down to them */
                g_current_view = VIEW_DEVICES;
            } else if (g_current_view == VIEW_APP) {
                ui_go_back();
            } else if (g_current_view == VIEW_DEVICES) {
                if (!app_page_open()) {
                    g_current_view = VIEW_ACTIVITIES;
                    if (home_has_pages()) home_open_page(home_last_page());
                }
            } else if (home_page_index(ui_current_page()) > 0) {
                home_open_page(home_page_view(home_page_index(ui_current_page()) - 1));
            } else if (g_current_view == VIEW_ACTIVITIES) {
                g_current_view = VIEW_SETTINGS;
                g_settings_subview = SETTINGS_VIEW_CATEGORIES;
            }
            render_screen();
            break;

        case 203: /* KEY_PROG4 (Next Tab) */
            if ((g_current_view == VIEW_SETTINGS || g_current_view == VIEW_PAIRING) && g_settings_dirty) {
                g_settings_dirty = false;
            }
            if (!is_remote_paired()) {
                if (g_current_view == VIEW_PAIRING) {
                    g_current_view = VIEW_SETTINGS;
                    g_settings_subview = SETTINGS_VIEW_SYSTEM;
                    g_selected_sub_item = 0;
                } else if (g_current_view == VIEW_NOT_PAIRED) {
                    g_current_view = VIEW_SETTINGS;
                    g_settings_subview = SETTINGS_VIEW_CATEGORIES;
                } else if (g_current_view == VIEW_SETTINGS) {
                    if (g_settings_subview != SETTINGS_VIEW_CATEGORIES) {
                        g_settings_subview = SETTINGS_VIEW_CATEGORIES;
                        g_factory_reset_stage = 0;
                        g_suspend_countdown_start_ms = 0;
                    } else {
                        g_current_view = VIEW_NOT_PAIRED;
                    }
                }
                render_screen();
                break;
            }
            /* and forward; the gesture screen and Settings keep what they do */
            if (activity_swipe_order() && remote_activity_running() && g_current_view != VIEW_GESTURES &&
                g_current_view != VIEW_PAIRING && g_current_view != VIEW_SETTINGS) {
                if (ui_go_forward()) render_screen();
                break;
            }
            if (g_current_view == VIEW_PAIRING) {
                g_current_view = VIEW_SETTINGS;
                g_settings_subview = SETTINGS_VIEW_SYSTEM;
                g_selected_sub_item = 0;
            } else if (g_current_view == VIEW_ACTIVITIES) {
                if (!home_next_page() && !app_page_open() && !ui_open_running_activity()) open_device_browser();
            } else if (g_current_view == VIEW_APP) {
                if (!ui_open_running_activity()) open_device_browser();
            } else if (g_current_view == VIEW_DEVICES || g_current_view == VIEW_GESTURES) {
                if (!numpad_open() && !favorites_open()) open_device_browser();
            } else if (g_current_view == VIEW_NUMPAD) {
                if (!favorites_open()) open_device_browser();
            } else if (g_current_view == VIEW_FAVORITES) {
                open_device_browser();
            } else if (g_current_view == VIEW_DEVICE_BROWSER) {
                g_current_view = VIEW_SETTINGS;
                g_settings_subview = SETTINGS_VIEW_CATEGORIES;
            } else if (g_current_view == VIEW_SETTINGS) {
                if (g_settings_subview != SETTINGS_VIEW_CATEGORIES) {
                    g_settings_subview = SETTINGS_VIEW_CATEGORIES;
                    g_factory_reset_stage = 0;
                    g_suspend_countdown_start_ms = 0;
                } else {
                    if (home_has_pages()) home_open_page(VIEW_ACTIVITIES);
                    else if (has_configured_activities()) g_current_view = VIEW_ACTIVITIES;
                    else open_device_browser();
                }
            }
            render_screen();
            break;

        case 148: /* KEY_PROG1 (Select / OK) */
            if (g_confirm_pending_rf_code == CONFIRM_TILE_OFF) {
                tile_off(true);
                return;
            }
            if (g_confirm_pending_rf_code != 0 && get_monotonic_ms() < g_confirm_pending_rf_deadline_ms) {
                int pending_rf = g_confirm_pending_rf_code;
                g_confirm_pending_rf_code = 0;
                g_confirm_pending_rf_deadline_ms = 0;
                show_notice(NULL, 0);
                activity_trigger_btn_t *matched_trig = NULL;
                for (int t = 0; t < g_act_trigger_count; t++) {
                    /* Help and the Sleep Timer need no confirmation */
                    if (g_act_triggers[t].atype == 0x04 || g_act_triggers[t].atype == RF_ATYPE_SLEEP_MENU) continue;
                    if ((g_act_triggers[t].rf_key_code != 0 && g_act_triggers[t].rf_key_code == pending_rf) ||
                        strcasecmp(g_act_triggers[t].button_name, rf_short_button_name(pending_rf)) == 0) {
                        matched_trig = &g_act_triggers[t];
                        break;
                    }
                }
                if (matched_trig) {
                    const char *target_id = matched_trig->target_act_id;
                    if (matched_trig->atype == 0x03) target_id = "-1";
                    if (strcmp(target_id, "-1") == 0 && strcmp(g_active_activity_id, "-1") == 0) {
                        trigger_power_off_resend(); /* Off while off (#534) */
                        break;
                    }
                    trigger_activity_switch(target_id, switch_target_name(target_id));
                    render_screen();
                    break;
                }
                /* OK confirms any other pending key too (number pad, hard key, gesture): it
                 * sends that key, never OK's own action on the selection */
                s_suppressed_up_code = 0;
                rf_send_button_event((uint16_t)pending_rf, 1);
                rf_send_button_event((uint16_t)pending_rf, 0);
                render_screen();
                break;
            }
            if (g_confirm_pending_idx >= 0 && g_confirm_pending_idx < g_activity_count &&
                get_monotonic_ms() < g_confirm_pending_deadline_ms) {
                int idx = g_confirm_pending_idx;
                bool restart = activity_confirm_is_restart();
                g_confirm_pending_idx = -1;
                g_confirm_pending_deadline_ms = 0;
                g_confirm_restart = false;
                show_notice(NULL, 0);
                if (restart) trigger_activity_restart(g_activities[idx].id, g_activities[idx].name);
                else trigger_activity_switch(g_activities[idx].id, g_activities[idx].name);
                render_screen();
                break;
            }
            if (g_current_view == VIEW_ACTIVITIES) {
                if (g_selected_activity >= 0 && g_selected_activity < g_activity_count) {
                    request_activity_switch_with_confirm(g_selected_activity);
                }
            } else if (g_current_view == VIEW_DEVICE_BROWSER) {
                device_browser_activate(g_browse_sel);
                render_screen();
            } else if (g_current_view == VIEW_DEVICES) {
                execute_active_dev_cmd(g_selected_device_cmd);
                render_screen();
            } else if (g_current_view == VIEW_NUMPAD) {
                numpad_press(g_numpad_sel);
                render_screen();
            } else if (g_current_view == VIEW_FAVORITES) {
                favorites_press(g_fav_sel);
                render_screen();
            } else if (g_current_view == VIEW_SETTINGS) {
                if (g_settings_subview == SETTINGS_VIEW_CATEGORIES) {
                    execute_settings_action(g_selected_category);
                } else {
                    execute_settings_action(g_selected_sub_item);
                }
                render_screen();
            } else if (g_current_view == VIEW_PAIRING) {
                execute_pairing_menu_opt(g_selected_pair_opt);
            } else if (g_current_view == VIEW_NOT_PAIRED) {
                ui_open_pairing_screen();
                render_screen();
            }
            break;

        case 158: /* KEY_BACK */
            if (g_current_view == VIEW_NOT_PAIRED) break;
            if (ui_current_page() == VIEW_ACTIVITIES ||
                (g_current_view == VIEW_DEVICE_BROWSER && !device_browser_in_sub() && home_lists_nothing())) {
                /* With touch off, Back on the home screen (its first page) opens Settings */
                g_current_view = VIEW_SETTINGS;
                g_settings_subview = SETTINGS_VIEW_CATEGORIES;
            } else {
                ui_go_back();
            }
            render_screen();
            break;
        default:
            break;
    }
}

/* Multi-second hold of Exit (174) + Menu (139, KEY_MENU; 127 is KEY_COMPOSE): pairing mode when
 * unpaired, else the rescue (rescue_open_settings()). Unpaired in no-screen mode the hold pairs and,
 * held on, is the rescue too: without a Hub nothing else brings the screen back. No setting or
 * binding changes these keys. */
static bool s_pair_exit_down = false;
static bool s_pair_menu_down = false;
static uint64_t s_pair_combo_down_ms = 0;
static bool s_pair_combo_fired = false;

/* The "Remote not paired" screen names the combo, so there it always works: is_remote_paired() can
 * still say yes (a radio event that looks like a link). Elsewhere only an unpaired remote pairs. */
static bool pair_combo_pairs(void) {
    return g_current_view == VIEW_NOT_PAIRED || !is_remote_paired();
}

/* The way back from any configuration, also with the Hub gone: touch, the touch keys and the screen
 * on, and Settings open, which the D-pad, OK and Back drive (nav_role_of_key()). */
static void rescue_open_settings(void) {
    printf("[*] Exit + Menu held %d ms: rescue, opening Settings\n", RESCUE_COMBO_HOLD_MS);
    /* Both went to the Hub when pressed: end them there, or it repeats their commands */
    remote_key_up(linux_to_harmony_rf_key(174));
    remote_key_up(linux_to_harmony_rf_key(139));
    if (g_pairing_state == 1) rf_stop_pairing(); /* the same hold started it, without a screen */
    bool restart = g_no_screen_mode && !g_fb_mem;
    g_touch_enabled = true;
    g_cap_buttons_enabled = true;
    g_no_screen_mode = false;
    save_settings_conf();
    if (restart) {
        /* Started without a screen: only a new start opens the display and the touch panel, as
         * after a settings push that turns the screen on */
        printf("[*] Screen on again: restarting remote_ui\n");
        fflush(stdout);
        _exit(0);
    }
    reset_idle_timer();
    ui_help_close();
    ui_sleep_close();
    ui_apps_close();
    remote_picture_close();
    remote_plugin_app_leave();
    ui_menu_close();
    ui_link_panel_dismiss();
    ui_clear_activity_confirm();
    if (unpair_prompt_open()) g_unpair_step = UNPAIR_OFF; /* a request to the Hub goes on */
    g_is_switching_activity = false; /* its overlay would keep the keys; the Hub goes on with the switch */
    g_current_view = VIEW_SETTINGS;
    g_settings_subview = SETTINGS_VIEW_CATEGORIES;
    g_selected_category = 0;
    g_selected_sub_item = 0;
    g_factory_reset_stage = 0;
    render_screen();
}

void pair_combo_key_event(int code, int value) {
    if (code == 174) {
        s_pair_exit_down = (value != 0);
    } else if (code == 139 || code == 127) {
        s_pair_menu_down = (value != 0);
    } else {
        return;
    }

    if (!s_pair_exit_down || !s_pair_menu_down) {
        s_pair_combo_down_ms = 0;
        if (!s_pair_exit_down && !s_pair_menu_down) {
            s_pair_combo_fired = false;
        }
        return;
    }

    if (value == 1 && !s_pair_combo_fired && g_pairing_state != 1) {
        s_pair_combo_down_ms = get_monotonic_ms();
    }
}

bool pair_combo_active(void) {
    return s_pair_combo_down_ms > 0;
}

bool pair_combo_check(uint64_t now_ms) {
    if (s_pair_combo_down_ms == 0) return false;
    if (g_pairing_state == 1 && !s_pair_combo_fired) {
        s_pair_combo_down_ms = 0;
        return false;
    }
    bool pairs = !s_pair_combo_fired && pair_combo_pairs();
    if (now_ms - s_pair_combo_down_ms < (pairs ? PAIR_COMBO_HOLD_MS : RESCUE_COMBO_HOLD_MS)) return false;
    /* The keys as they are now: a release can still wait in the queue */
    if (g_btn_fd >= 0) {
        s_pair_exit_down = remote_hard_key_down(174);
        s_pair_menu_down = remote_hard_key_down(139) || remote_hard_key_down(127);
        if (!s_pair_exit_down || !s_pair_menu_down) {
            s_pair_combo_down_ms = 0;
            return false;
        }
    }
    /* never into a running update: it ends by itself, 60 s after its last packet at the latest */
    if (!pairs && g_is_ota_updating) return false;

    s_pair_combo_fired = true;
    if (!pairs) {
        s_pair_combo_down_ms = 0;
        rescue_open_settings();
        return true;
    }
    if (!g_no_screen_mode) s_pair_combo_down_ms = 0; /* else held on it is the rescue */
    printf("[*] Exit + Menu held %d ms while unpaired: starting RF pairing...\n", PAIR_COMBO_HOLD_MS);
    ui_open_pairing_screen();
    rf_start_pairing();
    render_screen();
    return true;
}

static int s_pending_open_page = -1;

void remote_request_open_page(uint8_t page) {
    __atomic_store_n(&s_pending_open_page, (int)page, __ATOMIC_RELEASE);
}

void remote_process_pending_open_page(void) {
    if (g_is_switching_activity || g_is_syncing_config || g_is_ota_updating) return;
    int page = __atomic_exchange_n(&s_pending_open_page, -1, __ATOMIC_ACQ_REL);
    if (page < 0) return;
    if (page == RF_PAGE_STAR_DEFAULT || page == RF_PAGE_HOME_DEFAULT)
        touch_key_default(page == RF_PAGE_STAR_DEFAULT ? RF_TOUCH_KEY_STAR : RF_TOUCH_KEY_HOME);
    else remote_open_page((uint8_t)page);
}

bool remote_open_page(uint8_t page) {
    reset_idle_timer();
    if (!g_screen_on) fb_set_blank(false);
    ui_charging_page_dismiss();
    ui_key_hint_dismiss();
    ui_link_panel_dismiss();
    ui_help_close();
    ui_sleep_close();
    ui_apps_close();
    remote_picture_close();
    remote_plugin_app_leave();
    ui_menu_close();

    if (!is_remote_paired()) {
        g_current_view = VIEW_NOT_PAIRED;
        g_screen_dirty = true;
        render_screen();
        return false;
    }

    bool opened = false;
    switch (page) {
        case RF_PAGE_ACTIVITIES:
            if (has_configured_activities()) {
                if (g_theme.footer_navigation) stock_go_home();
                else {
                    home_select_running();
                    g_current_view = VIEW_ACTIVITIES;
                }
                opened = true;
            }
            break;
        case RF_PAGE_DEVICES:
            open_device_browser();
            opened = true;
            break;
        case RF_PAGE_FAVORITES:
            if (get_active_btn_count(RF_CTYPE_FAVORITE) > 0 && favorites_open()) opened = true;
            break;
        case RF_PAGE_NUMPAD:
            if (numpad_open()) opened = true;
            break;
        case RF_PAGE_MENU:
            ui_menu_open();
            opened = true;
            break;
        default:
            break;
    }
    if (!opened) {
        /* Guard 8: missing, disabled or unknown page falls back to Activities, or Devices without activities. */
        if (has_configured_activities()) {
            if (g_theme.footer_navigation) stock_go_home();
            else {
                home_select_running();
                g_current_view = VIEW_ACTIVITIES;
            }
        } else {
            open_device_browser();
        }
    }
    g_screen_dirty = true;
    render_screen();
    return opened;
}

static void touch_key_default(uint8_t key_idx) {
    ui_menu_close();
    if (!is_remote_paired()) {
        g_current_view = VIEW_NOT_PAIRED;
        g_screen_dirty = true;
        render_screen();
        return;
    }
    bool want_acts = (key_idx == RF_TOUCH_KEY_STAR)
        ? has_configured_activities()
        : (home_opens_activities() && has_configured_activities());
    if (want_acts) {
        if (g_theme.footer_navigation) stock_go_home();
        else {
            home_select_running();
            g_current_view = VIEW_ACTIVITIES;
        }
    } else {
        open_device_browser();
    }
    g_screen_dirty = true;
    render_screen();
}

static void touch_key_run_local(uint8_t key_idx, const touch_key_stage_t *st) {
    if (!st || st->action == RF_TK_NONE) {
        touch_key_default(key_idx);
        return;
    }
    if (st->action == RF_TK_PAGE) {
        if (!remote_open_page(st->page)) touch_key_default(key_idx);
        return;
    }
    if (st->action == RF_TK_APP) {
        ui_charging_page_dismiss();
        ui_key_hint_dismiss();
        ui_link_panel_dismiss();
        ui_help_close();
        ui_sleep_close();
        ui_apps_close();
        remote_picture_close();
        ui_menu_close();
        if (st->app[0] && remote_plugin_app_launch(st->app, 0, NULL, false) == 0) {
            g_screen_dirty = true;
            render_screen();
            return;
        }
        /* Guard 8: missing/removed app falls back to default (never silent). */
        touch_key_default(key_idx);
        return;
    }
    touch_key_default(key_idx);
}

/* Ends the press of a Home key the Hub handles; does nothing when none is down */
static void home_hub_release(void) {
    if (!s_home_hub_down_ms) return;
    s_home_hub_down_ms = 0;
    rf_send_touch_key(RF_KEY_HOME, 0, NULL);
}

static void touch_key_fire(uint8_t key_idx, uint8_t stage) {
    if (!is_remote_paired()) {
        ui_menu_close();
        g_current_view = VIEW_NOT_PAIRED;
        g_screen_dirty = true;
        render_screen();
        return;
    }
    touch_key_entry_t e;
    if (!remote_touch_keys_lookup(key_idx, g_active_activity_id, &e)) {
        touch_key_default(key_idx);
        return;
    }
    if (e.hub_handled) {
        /* Guard 6: link known lost -> default immediately; else wait up to TOUCH_KEY_HUB_TIMEOUT_MS. */
        uint16_t code = (key_idx == RF_TOUCH_KEY_STAR) ? RF_KEY_STAR : RF_KEY_HOME;
        uint8_t seq = 0;
        /* The lock is held while the press goes out: the ACK can arrive on the radio thread at
         * once, and remote_touch_key_note_ack() then waits for the number. */
        pthread_mutex_lock(&s_tk_wait_lock);
        s_tk_late_drop_until_ms = 0;
        s_tk_hub_waiting = rf_send_touch_key(code, 1, &seq);
        s_tk_hub_seq = seq;
        s_tk_hub_key = key_idx;
        s_tk_hub_deadline_ms = get_monotonic_ms() + TOUCH_KEY_HUB_TIMEOUT_MS;
        bool sent = s_tk_hub_waiting;
        pthread_mutex_unlock(&s_tk_wait_lock);
        bool held = key_idx == RF_TOUCH_KEY_HOME && s_home_hub_down_ms;
        if (!sent) {
            if (held) s_home_hub_down_ms = 0;
            touch_key_default(key_idx);
            return;
        }
        s_tk_fetch_ms = get_monotonic_ms() + TOUCH_KEY_FETCH_MS;
        if (!held) rf_send_touch_key(code, 0, NULL); /* Star's hold is the menu, a tap has no hold */
        return;
    }
    if (stage >= RF_TOUCH_STAGE_COUNT) stage = RF_TOUCH_STAGE_SHORT;
    touch_key_run_local(key_idx, &e.stages[stage]);
}

void remote_touch_key_note_ack(uint8_t seq) {
    pthread_mutex_lock(&s_tk_wait_lock);
    if (s_tk_hub_waiting && ((seq ^ s_tk_hub_seq) & 0x0F) == 0) { /* a frame carries 4 bits of it */
        s_tk_hub_waiting = false;
    }
    pthread_mutex_unlock(&s_tk_wait_lock);
}

bool remote_touch_key_consume_late_reply(void) {
    bool drop = false;
    pthread_mutex_lock(&s_tk_wait_lock);
    if (s_tk_late_drop_until_ms) {
        drop = (get_monotonic_ms() <= s_tk_late_drop_until_ms);
        s_tk_late_drop_until_ms = 0;
    }
    pthread_mutex_unlock(&s_tk_wait_lock);
    return drop;
}

void remote_touch_keys_tick(uint64_t now_ms) {
    if (s_home_down_ms > 0 && !s_home_long_fired && now_ms - s_home_down_ms >= TOUCH_KEY_LONG_MS) {
        s_home_long_fired = true;
        touch_key_fire(RF_TOUCH_KEY_HOME, RF_TOUCH_STAGE_LONG);
    }
    for (int k = 0; k < RF_TOUCH_KEY_COUNT; k++) {
        if (s_tk_dbl_pending[k] && now_ms >= s_tk_dbl_deadline_ms[k]) {
            s_tk_dbl_pending[k] = false;
            touch_key_fire((uint8_t)k, RF_TOUCH_STAGE_SHORT);
        }
    }
    remote_rf_fetch_tick(now_ms);
    if (s_home_hub_down_ms && now_ms >= s_home_hub_hold_ms) {
        /* the kernel's key state ends it too: a release that was never read would hold the key */
        if ((!fd_keys_down(g_touch_fd, 102, 102) && !remote_hard_key_down(102)) ||
            now_ms - s_home_hub_down_ms > KEY_REPEAT_MAX_MS) {
            home_hub_release();
        } else {
            rf_send_touch_key(RF_KEY_HOME, 2, NULL);
            s_home_hub_hold_ms = now_ms + KEY_HOLD_REPEAT_MS;
        }
    }
    bool timed_out = false;
    uint8_t key_idx = 0;
    pthread_mutex_lock(&s_tk_wait_lock);
    if (s_tk_hub_waiting && now_ms >= s_tk_hub_deadline_ms) {
        key_idx = s_tk_hub_key;
        s_tk_hub_waiting = false;
        s_tk_late_drop_until_ms = now_ms + 2000;
        timed_out = true;
    }
    bool waiting = s_tk_hub_waiting;
    pthread_mutex_unlock(&s_tk_wait_lock);
    if (timed_out) {
        s_tk_fetch_ms = 0;
        /* the default ran for this press: a hold would make the Hub run the key as well */
        if (key_idx == RF_TOUCH_KEY_HOME) home_hub_release();
        touch_key_default(key_idx);
    } else if (s_tk_fetch_ms && now_ms >= s_tk_fetch_ms) {
        /* The radio hands over the Hub's ACK only with a frame the remote sends (RF_PM_ACTIVE,
         * docs/HARMONY_RF_PROTOCOL.md 4.2). One more after the ACK: a page can follow it. */
        s_tk_fetch_ms = waiting ? now_ms + TOUCH_KEY_FETCH_MS : 0;
        rf_send_fetch();
    }
}

int remote_touch_keys_wait_ms(uint64_t now_ms) {
    uint64_t due[] = { remote_rf_fetch_next_ms(), s_tk_fetch_ms, s_home_hub_down_ms ? s_home_hub_hold_ms : 0 };
    int wait = -1;
    for (size_t i = 0; i < sizeof(due) / sizeof(due[0]); i++) {
        if (!due[i]) continue;
        int ms = due[i] > now_ms ? (int)(due[i] - now_ms) : 0;
        if (wait < 0 || ms < wait) wait = ms;
    }
    return wait;
}
