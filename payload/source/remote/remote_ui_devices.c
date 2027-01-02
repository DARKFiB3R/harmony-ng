#include "remote_ir.h"
#include "remote_ui.h"
#include "remote_picture.h"
#include "remote_fb.h"
#include "remote_config.h"
#include "remote_rf.h"
#include "remote_input.h"
#include "remote_ui_scroll.h"
#include "remote_command_text.h"
#include "remote_ha.h"
#include "remote_plugin_app.h"
#include "remote_theme.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static bool label_is_rtl(const char *text) {
    const unsigned char *p = (const unsigned char *)text;
    for (; *p; ++p) {
        if ((*p == 0xd7 && p[1] >= 0x90 && p[1] <= 0xbf) ||
            (*p == 0xd6 && p[1] >= 0x90 && p[1] <= 0xbf)) return true;
        if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z')) return false;
    }
    return false;
}

typedef struct {
    int x, y, w, h;
    uint8_t width_enum;
} screen_btn_rect_t;

/* Height of a third-width button (screen button or favorite) that is h px tall with Row Height
 * Normal: above Normal it is a tile at least as tall as it is wide */
int ui_tile_h(int w, int h) {
    if (g_row_size == ROW_SIZE_NORMAL || g_theme.footer_navigation) return h;
    int tall = w + ui_row_size_extra();
    return tall > h ? tall : h;
}

/* A tile's icon with the caption below it; false when the icon cannot be drawn */
bool ui_draw_tile(int x, int y, int w, int h, const char *icon, const char *caption, uint16_t colour) {
    int size = h / 2 > 40 ? 40 : h / 2;
    if (!blit_png_file(x + (w - size) / 2, y + 4, size, size, icon)) return false;
    ui_label(x + 2, y + size + 4, w - 4, h - size - 5, caption, &g_font_main, colour, true);
    return true;
}

/* The grids of the home and of an activity's buttons, in the pickers' order (Display > Layout) */
const uint8_t ui_grid_choices[UI_GRID_CHOICES] = {
    RF_GRID_1X2, RF_GRID_1X3, RF_GRID_2X3, RF_GRID_2X4, RF_GRID_2X5, RF_GRID_3X5
};

static int compute_screen_btn_rects(screen_btn_rect_t *rects, int max, int *out_total_h) {
    int total = get_active_btn_count(RF_CTYPE_SCREEN_BTN);
    int row_h = ui_screen_btn_row_h();
    const int gap = ui_screen_btn_gap(), left = card_menus() ? CARD_X : 8;
    const int avail_w = card_menus() ? CARD_W : FB_WIDTH - 20; /* 8 px left, 12 px right (clears scrollbar) */
    if (activity_grid() != RF_GRID_DEFAULT) {
        int cols, visible;
        ui_grid_dims(activity_grid(), &cols, &visible);
        int pitch = (activity_screen_bottom() - UI_CONTENT_Y + gap) / visible;
        int width = (avail_w - (cols - 1) * gap) / cols;
        for (int i = 0; rects && i < total && i < max; ++i) {
            int col = i % cols;
            if (remote_lang_is_rtl()) col = cols - 1 - col;
            rects[i] = (screen_btn_rect_t){left + col * (width + gap),
                UI_CONTENT_Y + (i / cols) * pitch, width, pitch - gap, RF_BTN_WIDTH_FULL};
        }
        if (out_total_h) *out_total_h = total ? ((total + cols - 1) / cols) * pitch - gap : 0;
        return total;
    }
    int cur_x = left, cur_y = UI_CONTENT_Y, line_h = 0;
    bool row_has = false;
    int written = 0;

    for (int i = 0; i < total; i++) {
        uint8_t w_enum = RF_BTN_WIDTH_FULL;
        get_active_btn_item(RF_CTYPE_SCREEN_BTN, i, NULL, 0, NULL, NULL, NULL, 0, NULL, &w_enum, NULL, NULL);
        int bw = avail_w;
        if (w_enum == RF_BTN_WIDTH_HALF) bw = (avail_w - gap) / 2;
        else if (w_enum == RF_BTN_WIDTH_THIRD) bw = (avail_w - 2 * gap) / 3;
        int bh = w_enum == RF_BTN_WIDTH_THIRD ? ui_tile_h(bw, row_h) : row_h;

        if (row_has && (w_enum == RF_BTN_WIDTH_FULL || cur_x + bw > left + avail_w + 1)) {
            cur_x = left;
            cur_y += line_h + gap;
            line_h = 0;
            row_has = false;
        }
        if (bh > line_h) line_h = bh;
        if (rects && written < max) {
            rects[written] = (screen_btn_rect_t){ cur_x, cur_y, bw, bh, w_enum };
        }
        written++;
        cur_x += bw + gap;
        row_has = true;
        if (w_enum == RF_BTN_WIDTH_FULL) {
            cur_x = left;
            cur_y += line_h + gap;
            line_h = 0;
            row_has = false;
        }
    }
    if (row_has) cur_y += line_h + gap;
    if (out_total_h) *out_total_h = cur_y > UI_CONTENT_Y ? (cur_y - UI_CONTENT_Y - gap) : 0;
    return total;
}

void screen_btns_item_y(int idx, int *top_rel, int *bot_rel, int *total_h) {
    screen_btn_rect_t rects[MAX_RF_BUTTONS];
    int n = compute_screen_btn_rects(rects, MAX_RF_BUTTONS, total_h);
    if (n > MAX_RF_BUTTONS) n = MAX_RF_BUTTONS;
    if (idx >= 0 && idx < n) {
        if (top_rel) *top_rel = rects[idx].y - UI_CONTENT_Y;
        if (bot_rel) *bot_rel = rects[idx].y - UI_CONTENT_Y + rects[idx].h;
    } else {
        if (top_rel) *top_rel = 0;
        if (bot_rel) *bot_rel = 0;
    }
}

/* The top of the row of screen buttons nearest to px, both from the top of the first row */
int screen_btns_nearest_row(int px) {
    screen_btn_rect_t rects[MAX_RF_BUTTONS];
    int n = compute_screen_btn_rects(rects, MAX_RF_BUTTONS, NULL), best = 0;
    for (int i = 0; i < n && i < MAX_RF_BUTTONS; i++) {
        int top = rects[i].y - UI_CONTENT_Y;
        if (abs(top - px) <= abs(best - px)) best = top;
    }
    return best;
}

int screen_btns_hit(int x, int y, int scroll) {
    int bottom = activity_screen_bottom();
    if (y < UI_CONTENT_Y || y >= bottom) return -1;
    screen_btn_rect_t rects[MAX_RF_BUTTONS];
    int n = compute_screen_btn_rects(rects, MAX_RF_BUTTONS, NULL);
    if (n > MAX_RF_BUTTONS) n = MAX_RF_BUTTONS;
    for (int i = 0; i < n; i++) {
        int sy = rects[i].y - scroll;
        if (x >= rects[i].x && x < rects[i].x + rects[i].w &&
            y >= sy && y < sy + rects[i].h) return i;
    }
    return -1;
}

bool execute_confirmable_btn(uint8_t ctype, int filtered_idx) {
    char label[RF_BUTTON_LABEL_SIZE] = {0};
    uint8_t btn_idx = 0, atype = 1, confirm = 0;
    if (get_active_btn_item(ctype, filtered_idx, label, sizeof(label), &btn_idx, &atype,
                            NULL, 0, NULL, NULL, NULL, &confirm) != 0) {
        return false;
    }
    if (confirm) {
        uint64_t now = get_monotonic_ms();
        if (g_confirm_pending_btn_ctype == ctype &&
            g_confirm_pending_btn_idx == filtered_idx &&
            now < g_confirm_pending_btn_deadline_ms) {
            g_confirm_pending_btn_ctype = 0;
            g_confirm_pending_btn_idx = -1;
            g_confirm_pending_btn_deadline_ms = 0;
            show_notice(NULL, 0);
        } else {
            g_confirm_pending_btn_ctype = ctype;
            g_confirm_pending_btn_idx = filtered_idx;
            g_confirm_pending_btn_deadline_ms = now + 4000;
            show_notice(tr(STR_PRESS_AGAIN_TO_CONFIRM), 3000);
            g_screen_dirty = true;
            return false;
        }
    }
    if (atype == 2) {
        trigger_activity_switch(g_switching_target_id, label);
    } else if (atype == 3) {
        trigger_activity_switch("-1", "PowerOff");
    } else if (atype == RF_ATYPE_SLEEP_MENU) {
        ui_sleep_open();
    } else {
        uint8_t has_ld = 0;
        for (int i = 0; i < g_rf_button_count; i++) {
            if (g_rf_buttons[i].context_type == ctype &&
                g_rf_buttons[i].btn_index == btn_idx &&
                strcmp(g_rf_buttons[i].context_id, g_active_activity_id) == 0) {
                has_ld = (g_rf_buttons[i].has_long || g_rf_buttons[i].has_double) ? 1 : 0;
                break;
            }
        }
        if (has_ld) {
            rf_send_screen_button_action(g_active_activity_id, btn_idx, label, ctype == RF_CTYPE_FAVORITE, RF_CMD_FLAG_PRESS);
            rf_send_screen_button_action(g_active_activity_id, btn_idx, label, ctype == RF_CTYPE_FAVORITE, RF_CMD_FLAG_RELEASE);
        } else if (ctype == RF_CTYPE_FAVORITE) {
            rf_send_favorite_button_press(g_active_activity_id, btn_idx, label);
        } else {
            rf_send_screen_button_press(g_active_activity_id, btn_idx, label);
        }
    }
    return true;
}

const rf_dev_cmd_t *browser_cmd(int n);
static void device_browser_send_cmd(int n, uint8_t dev_flags);
static void list_group_opened(int level);

static struct {
    bool pending;
    bool hold_sent;
    bool dead; /* another screen came up under the finger: the rest of the touch does nothing */
    bool is_browser;
    uint8_t ctype;
    uint8_t btn_idx;
    int ui_idx;
    unsigned pulse;
    char label[RF_BUTTON_LABEL_SIZE];
    int down_x;
    int down_y;
    uint64_t down_ms;
    uint64_t last_repeat_ms;
} s_touch_btn;

void ui_draw_hold_dots(int right_x, int cy, unsigned pulse) {
    int active = (int)(pulse % 3);
    for (int i = 0; i < 3; i++) {
        int dx = right_x - (2 - i) * 8;
        if (i == active) {
            fb_fill_rect(dx - 2, cy - 2, 4, 4, RGB_TEAL);
        } else {
            fb_fill_rect(dx - 1, cy - 1, 3, 3, fb_mix(RGB_BG, RGB_TEAL, 45));
        }
    }
}

void ui_draw_hold_feedback(int x, int y, int w, int h, unsigned pulse) {
    fb_draw_rect(x, y, w, h, RGB_TEAL);
    if (w > 4 && h > 4) fb_draw_rect(x + 1, y + 1, w - 2, h - 2, RGB_TEAL);
    fb_fill_rect(x, y, 3, h, RGB_TEAL);
    if (w >= 48) {
        int dy = (w >= 120) ? (y + h / 2) : (y + 8);
        ui_draw_hold_dots(x + w - 8, dy, pulse);
    }
}

/* Another screen lies over the page with the buttons, or its tables are being replaced */
static bool page_covered(void) {
    return g_menu_open || ui_help_active() || ui_sleep_active() || ui_now_playing_active() || g_link_panel_open || g_key_hint_pending ||
           g_charging_page_until_ms || g_is_syncing_config || g_is_switching_activity || g_is_ota_updating ||
           ui_apps_active() || remote_plugin_app_foreground() || remote_picture_active();
}

void screen_btn_touch_down(int x, int y, uint64_t now_ms) {
    s_touch_btn.pending = false;
    s_touch_btn.hold_sent = false;
    s_touch_btn.dead = false;
    s_touch_btn.is_browser = false;
    s_touch_btn.ui_idx = -1;
    s_touch_btn.pulse = 0;
    if (page_covered() || y < UI_CONTENT_Y || y >= FB_HEIGHT) return;
    if (g_current_view == VIEW_DEVICE_BROWSER) {
        if (g_browse_dev < 0) return;
        int idx = list_item_at(x, y);
        if (idx < 0) return;
        const rf_dev_cmd_t *c = browser_cmd(idx);
        if (!c || (c->flags & RF_BTN_FLAG_CONFIRM)) return;
        /* A Home Assistant slider or select takes a tap (device_browser_activate_at), not a
         * hold; nothing of a Home Assistant device while its bridge is away (5.3) */
        if (remote_ha_is_device(g_browse_dev)) {
            uint8_t kind = remote_ha_kind(g_browse_dev, c->cmd_idx);
            if (remote_ha_device_away(g_browse_dev) || (kind != RF_HA_KIND_BUTTON && kind != RF_HA_KIND_SWITCH)) return;
        }
        s_touch_btn.pending = true;
        s_touch_btn.hold_sent = false;
        s_touch_btn.is_browser = true;
        s_touch_btn.ui_idx = idx;
        s_touch_btn.btn_idx = (uint8_t)idx;
        s_touch_btn.pulse = 0;
        rf_label_copy(s_touch_btn.label, sizeof(s_touch_btn.label), c->name);
        s_touch_btn.down_x = x;
        s_touch_btn.down_y = y;
        s_touch_btn.down_ms = now_ms;
        s_touch_btn.last_repeat_ms = now_ms;
        return;
    }
    if (g_current_view != VIEW_DEVICES && g_current_view != VIEW_FAVORITES) return;
    int idx = list_item_at(x, y);
    if (idx < 0) return;
    uint8_t ctype = (g_current_view == VIEW_FAVORITES) ? RF_CTYPE_FAVORITE : RF_CTYPE_SCREEN_BTN;
    char label[RF_BUTTON_LABEL_SIZE] = {0};
    uint8_t btn_idx = 0, atype = 1, confirm = 0;
    if (get_active_btn_item(ctype, idx, label, sizeof(label), &btn_idx, &atype,
                            NULL, 0, NULL, NULL, NULL, &confirm) != 0) return;
    if (atype != 1 || confirm) return;
    s_touch_btn.pending = true;
    s_touch_btn.hold_sent = false;
    s_touch_btn.is_browser = false;
    s_touch_btn.ctype = ctype;
    s_touch_btn.ui_idx = idx;
    s_touch_btn.btn_idx = btn_idx;
    s_touch_btn.pulse = 0;
    rf_label_copy(s_touch_btn.label, sizeof(s_touch_btn.label), label);
    s_touch_btn.down_x = x;
    s_touch_btn.down_y = y;
    s_touch_btn.down_ms = now_ms;
    s_touch_btn.last_repeat_ms = now_ms;
}

bool screen_btn_held(void) {
    return s_touch_btn.pending && s_touch_btn.hold_sent;
}

/* A button held longer than this no longer keeps the screen on, as a swipe (remote_ui_gestures.c):
 * something lying on the glass does not empty the battery */
#define SCREEN_BTN_AWAKE_MAX_MS (60 * 1000)

bool screen_btn_keeps_awake(void) {
    return screen_btn_held() && ms_since(get_monotonic_ms(), s_touch_btn.down_ms) <= SCREEN_BTN_AWAKE_MAX_MS;
}

bool screen_btn_is_held(uint8_t ctype, int idx, bool is_browser, unsigned *pulse_out) {
    if (!s_touch_btn.pending || !s_touch_btn.hold_sent) return false;
    if (s_touch_btn.is_browser != is_browser) return false;
    if (!is_browser && s_touch_btn.ctype != ctype) return false;
    if (s_touch_btn.ui_idx != idx) return false;
    if (pulse_out) *pulse_out = s_touch_btn.pulse;
    return true;
}

void screen_btn_touch_move(int x, int y) {
    if (!s_touch_btn.pending || s_touch_btn.hold_sent) return;
    int slop = touch_tap_slop();
    if (abs(x - s_touch_btn.down_x) > slop || abs(y - s_touch_btn.down_y) > slop) {
        s_touch_btn.pending = false;
    }
}

void screen_btn_touch_tick(uint64_t now_ms) {
    if (!s_touch_btn.pending) return;
    if (page_covered()) {
        /* A press not sent yet stays unsent, a held button is released now. The lift is no tap,
         * neither on that screen nor, when it has gone by then, on the button. */
        screen_btn_touch_up();
        s_touch_btn.dead = true;
        return;
    }
    if (!s_touch_btn.hold_sent) {
        if (now_ms >= s_touch_btn.down_ms + 150) {
            s_touch_btn.hold_sent = true;
            s_touch_btn.last_repeat_ms = now_ms;
            s_touch_btn.pulse = 0;
            remote_haptic_tap();
            if (s_touch_btn.is_browser) {
                device_browser_send_cmd(s_touch_btn.ui_idx, RF_DEV_CMD_FLAG_PRESS);
            } else {
                rf_send_screen_button_action(g_active_activity_id, s_touch_btn.btn_idx, s_touch_btn.label,
                                             s_touch_btn.ctype == RF_CTYPE_FAVORITE, RF_CMD_FLAG_PRESS);
            }
            g_screen_dirty = true;
        }
    } else if (now_ms >= s_touch_btn.last_repeat_ms +
                          (s_touch_btn.pulse ? KEY_HOLD_REPEAT_MS : KEY_HOLD_FIRST_MS)) {
        s_touch_btn.last_repeat_ms = now_ms;
        s_touch_btn.pulse++;
        if (s_touch_btn.is_browser) {
            device_browser_send_cmd(s_touch_btn.ui_idx, RF_DEV_CMD_FLAG_HOLD);
        } else {
            rf_send_screen_button_action(g_active_activity_id, s_touch_btn.btn_idx, s_touch_btn.label,
                                         s_touch_btn.ctype == RF_CTYPE_FAVORITE, RF_CMD_FLAG_HOLD);
        }
        g_screen_dirty = true;
    }
}

bool screen_btn_touch_up(void) {
    if (s_touch_btn.dead) {
        s_touch_btn.dead = false;
        return true;
    }
    if (!s_touch_btn.pending) return false;
    bool was_held = s_touch_btn.hold_sent;
    bool was_browser = s_touch_btn.is_browser;
    int ui_idx = s_touch_btn.ui_idx;
    s_touch_btn.pending = false;
    s_touch_btn.hold_sent = false;
    s_touch_btn.is_browser = false;
    s_touch_btn.ui_idx = -1;
    if (was_held) {
        if (was_browser) {
            device_browser_send_cmd(ui_idx, RF_DEV_CMD_FLAG_RELEASE);
        } else {
            rf_send_screen_button_action(g_active_activity_id, s_touch_btn.btn_idx, s_touch_btn.label,
                                         s_touch_btn.ctype == RF_CTYPE_FAVORITE, RF_CMD_FLAG_RELEASE);
        }
        g_screen_dirty = true;
        return true;
    }
    return false;
}

void execute_active_dev_cmd(int filtered_idx) {
    execute_confirmable_btn(RF_CTYPE_SCREEN_BTN, filtered_idx);
}

/* ---- the receiver on the volume keys ---- */

#define RCV_ICON_W 17

static const font_aa_t *rcv_small_font(void) {
    return g_theme.font_main_base ? g_theme.font_main_base : &g_font_main;
}

void receiver_level_text(char *out, size_t sz) {
    if (g_receiver.muted) snprintf(out, sz, "%s", tr(STR_MUTED));
    else if (g_receiver.level[0]) snprintf(out, sz, "%s", g_receiver.level);
    else if (g_receiver.percent != RF_RCV_NO_VOLUME) snprintf(out, sz, "%u%%", g_receiver.percent);
    else out[0] = '\0';
}

/* A speaker with up to two waves, or a cross when muted. 15 px wide, centred on cy. */
static void draw_speaker(int x, int cy, uint16_t ink) {
    fb_fill_rect(x, cy - 2, 3, 5, ink);
    for (int i = 0; i < 5; i++) fb_fill_rect(x + 3 + i, cy - 2 - i, 1, 5 + 2 * i, ink);
    if (g_receiver.muted) {
        for (int i = 0; i < 5; i++) {
            fb_fill_rect(x + 10 + i, cy - 2 + i, 1, 2, ink);
            fb_fill_rect(x + 10 + i, cy + 2 - i, 1, 2, ink);
        }
        return;
    }
    fb_fill_rect(x + 10, cy - 2, 1, 5, ink);
    if (g_receiver.percent != RF_RCV_NO_VOLUME && g_receiver.percent < 34) return;
    fb_fill_rect(x + 12, cy - 5, 1, 2, ink);
    fb_fill_rect(x + 13, cy - 3, 1, 7, ink);
    fb_fill_rect(x + 12, cy + 4, 1, 2, ink);
}

int receiver_level_width(const font_aa_t *font) {
    char level[24];
    receiver_level_text(level, sizeof(level));
    return level[0] ? RCV_ICON_W + 2 + fb_text_width_aa(level, font) : 0;
}

/* The level with its speaker, ending at right. Returns the width it took. */
int draw_receiver_level(int right, int cy, const font_aa_t *font) {
    char level[24];
    receiver_level_text(level, sizeof(level));
    if (!level[0]) return 0;
    int w = receiver_level_width(font);
    draw_speaker(right - w, cy, g_receiver.muted ? RGB_RED : RGB_TEAL);
    fb_draw_text_aa(right - w + RCV_ICON_W + 2, cy - font->height / 2, level,
                    g_receiver.muted ? RGB_RED : RGB_WHITE, font);
    return w;
}

/* The parts that are there, with a dot between them */
static void join_parts(char *out, size_t sz, const char *a, const char *b, const char *c) {
    const char *part[3] = { a, b, c };
    size_t n = 0;
    out[0] = '\0';
    for (int i = 0; i < 3; i++) {
        if (!part[i][0] || n >= sz) continue;
        n += (size_t)snprintf(out + n, sz - n, "%s%s", n ? " \xC2\xB7 " : "", part[i]);
    }
}

/* Mode, input and signal in one line. What does not fit goes in this order: the input, then the
 * signal; the mode stays, it is what the user can change. */
void receiver_detail_text(char *out, size_t sz, const font_aa_t *font, int max_w) {
    char all[96];
    const remote_receiver_t *r = &g_receiver;
    join_parts(all, sizeof(all), r->mode, r->input, r->signal);
    if (r->input[0] && (r->mode[0] || r->signal[0]) && fb_text_width_aa(all, font) > max_w)
        join_parts(all, sizeof(all), r->mode, r->signal, "");
    if (r->mode[0] && fb_text_width_aa(all, font) > max_w) snprintf(all, sizeof(all), "%s", r->mode);
    fb_fit_text_aa(out, sz, all, font, max_w);
}

/* The second line of a panel: "TV - PCM 2.0", the signal alone when both do not fit */
static void receiver_source_text(char *out, size_t sz, const font_aa_t *font, int max_w) {
    char all[64];
    join_parts(all, sizeof(all), g_receiver.input, g_receiver.signal, "");
    if (g_receiver.signal[0] && fb_text_width_aa(all, font) > max_w) snprintf(all, sizeof(all), "%s", g_receiver.signal);
    fb_fit_text_aa(out, sz, all, font, max_w);
}

static bool receiver_two_lines(void) {
    return g_receiver.mode[0] && (g_receiver.signal[0] || g_receiver.input[0]);
}

/* The panel with two lines, on every page. 36 px leave room for five rows of buttons in the
 * themes with a gesture handle, three in Original (normal size). */
static int receiver_panel_h(void) {
    int h = 2 * rcv_small_font()->height + 6;
    return h < 36 ? 36 : h;
}

bool receiver_row_is(const char *device_id) {
    return g_receiver.shown && !strcmp(device_id, g_receiver.device_id);
}

/* The activities whose device reported something. The state arrives a moment after the page of a
 * started activity is drawn: its strip has its room from the first frame, so no key moves under
 * the finger. Kept in RAM; the first run after a restart of the remote learns it again. */
#define RCV_ROOMS 8
#define RCV_SETTLE_MS 3000 /* right after a switch the last activity's state may still be here */
typedef struct {
    char act[sizeof(g_active_activity_id)];
    char device_id[sizeof(g_receiver.device_id)];
    bool two_lines; /* never back to one while the remote runs: the page would move again */
} receiver_room_t;
static receiver_room_t s_rooms[RCV_ROOMS];

static receiver_room_t *receiver_room(const char *act_id) {
    for (int i = 0; act_id[0] && i < RCV_ROOMS; i++)
        if (!strcmp(s_rooms[i].act, act_id)) return &s_rooms[i];
    return NULL;
}

/* The device whose own page keeps the panel's room. Its commands must not move while the page is
 * open: switched off there, the receiver leaves the Hub's list and its state goes. */
static char s_page_dev[sizeof(g_rf_devices[0].id)];

static bool receiver_has_room(const char *device_id) {
    if (receiver_row_is(device_id)) return true;
    if (!remote_activity_running()) return false;
    for (int i = 0; i < RCV_ROOMS; i++)
        if (s_rooms[i].act[0] && !strcmp(s_rooms[i].device_id, device_id)) return true;
    return false;
}

/* The open page's device, NULL without one */
static const char *receiver_page_dev(void) {
    return g_browse_dev >= 0 && g_browse_dev < g_rf_device_count ? g_rf_devices[g_browse_dev].id : NULL;
}

/* Each frame: notes the running activity's receiver. An activity that ran without one (its device
 * was changed or stopped reporting) loses its room when the next one starts. */
void receiver_track(void) {
    static char run[sizeof(g_active_activity_id)];
    static uint64_t since;
    static bool seen;
    static int next;
    uint64_t now = get_monotonic_ms();
    const char *page = receiver_page_dev();
    if (!page) s_page_dev[0] = '\0';
    else if (strcmp(s_page_dev, page) != 0) snprintf(s_page_dev, sizeof(s_page_dev), "%s", receiver_has_room(page) ? page : "");
    if (strcmp(run, g_active_activity_id) != 0) {
        receiver_room_t *old = receiver_room(run);
        if (old && !seen) old->act[0] = '\0';
        snprintf(run, sizeof(run), "%s", g_active_activity_id);
        since = now;
        seen = false;
    }
    if (!g_receiver.shown || !remote_activity_running() || now - since < RCV_SETTLE_MS) return;
    seen = true;
    receiver_room_t *r = receiver_room(run);
    if (!r) {
        r = &s_rooms[next];
        next = (next + 1) % RCV_ROOMS;
        memset(r, 0, sizeof(*r));
        snprintf(r->act, sizeof(r->act), "%s", run);
    }
    snprintf(r->device_id, sizeof(r->device_id), "%s", g_receiver.device_id);
    r->two_lines |= receiver_two_lines();
}

/* The room the strip takes, before its state is there too. The device's own row carries the state
 * on the activity card, so only a page without that row needs a strip. */
int receiver_strip_h(void) {
    ui_view_t view = ui_render_view();
    if ((view != VIEW_DEVICES && view != VIEW_NUMPAD) || !remote_activity_running()) return 0;
    if (np_has_session()) {
        if (view == VIEW_DEVICES && get_active_btn_count(RF_CTYPE_SCREEN_BTN) <= 0) return 0;
        return 46 + 6; /* 46 px docked Now Playing bar above gesture handle (Section 8.1) */
    }
    const receiver_room_t *room = receiver_room(g_active_activity_id);
    if (!g_receiver.shown && !room) return 0;
    if (view == VIEW_DEVICES && get_active_btn_count(RF_CTYPE_SCREEN_BTN) <= 0) {
        const char *dev = g_receiver.shown ? g_receiver.device_id : room->device_id;
        const rf_activity_t *act = rf_activity_by_id(g_active_activity_id);
        for (int i = 0; act && i < act->dev_count && i < HERO_DEVICE_ROWS; i++)
            if (act->devs[i] < g_rf_device_count && !strcmp(g_rf_devices[act->devs[i]].id, dev)) return 0;
    }
    bool two = (g_receiver.shown && receiver_two_lines()) || (room && room->two_lines);
    return (two ? receiver_panel_h() : rcv_small_font()->height + 13) + 6;
}

static int receiver_strip_top(void) {
    return ui_render_view() == VIEW_NUMPAD ? ui_content_bottom() - receiver_strip_h() : activity_screen_bottom() + 4;
}

/* How loud, in the device's own words, over a thin meter; at the other end the sound mode over
 * the input and the signal. */
static void draw_receiver_sound(int x, int y, int w, int h) {
    const font_aa_t *f = rcv_small_font();
    bool two = receiver_two_lines() && h >= 2 * f->height + 2;
    bool meter = g_receiver.percent != RF_RCV_NO_VOLUME && h >= f->height + 12;
    const font_aa_t *lf = f;
    if (two && g_font_title.height + (meter ? 5 : 0) <= h) lf = &g_font_title;
    else if (two && g_theme.font_title_base && g_theme.font_title_base->height + (meter ? 5 : 0) <= h) lf = g_theme.font_title_base;
    int lw = receiver_level_width(lf);
    int block = lf->height + (meter ? 5 : 0), top = y + (h - block) / 2;
    if (lw) draw_receiver_level(x + lw, top + lf->height / 2, lf);
    if (lw && meter) {
        uint16_t track = fb_mix(RGB_CARD, RGB_TEXT_MUTED, 9);
        int my = top + lf->height + 2, fill = g_receiver.muted ? 0 : lw * g_receiver.percent / 100;
        fb_round(x, my, lw, 3, 1, track, track);
        if (fill > 2) fb_round(x, my, fill, 3, 1, RGB_TEAL, RGB_TEAL);
    }
    int right = x + w, room = w - (lw ? lw + 10 : 0);
    char fit[96];
    if (two) {
        int ty = y + (h - 2 * f->height) / 2;
        fb_fit_text_aa(fit, sizeof(fit), g_receiver.mode, f, room);
        fb_draw_text_aa(right - fb_text_width_aa(fit, f), ty, fit, RGB_WHITE, f);
        receiver_source_text(fit, sizeof(fit), f, room);
        fb_draw_text_aa(right - fb_text_width_aa(fit, f), ty + f->height, fit, RGB_TEXT_MUTED, f);
    } else {
        receiver_detail_text(fit, sizeof(fit), f, room);
        fb_draw_text_aa(right - fb_text_width_aa(fit, f), y + (h - f->height) / 2, fit, RGB_TEXT_MUTED, f);
    }
}

static void draw_receiver_panel(int y, int h) {
    int x = 8, w = FB_WIDTH - 16;
    fb_round(x, y, w, h, 10, RGB_CARD_BORDER, RGB_CARD_BORDER);
    fb_round(x + 1, y + 1, w - 2, h - 2, 9, RGB_CARD, RGB_CARD);
    draw_receiver_sound(x + 11, y + 1, w - 22, h - 3);
}

void render_receiver_strip(void) {
    int h = receiver_strip_h();
    if (!h) return;
    if (np_has_session()) {
        fb_clip_reset();
        np_draw_dock_bar(8, receiver_strip_top(), FB_WIDTH - 16, h - 6, g_receiver.shown);
        return;
    }
    if (!g_receiver.shown) return;
    fb_clip_reset();
    draw_receiver_panel(receiver_strip_top(), h - 6);
}

bool receiver_strip_hit(int x, int y) {
    int h = receiver_strip_h(), top = receiver_strip_top();
    return h > 0 && (np_has_session() || g_receiver.shown) && x >= 8 && x < FB_WIDTH - 8 && y >= top && y < top + h - 6;
}

/* The receiver's own page opens with its state, above the commands that change it. The room is
 * there without the state too, for a receiver a strip showed before and until the page closes. */
static int receiver_page_h(void) {
    const char *page = receiver_page_dev();
    if (!page || !(strcmp(s_page_dev, page) == 0 || receiver_has_room(page))) return 0;
    return receiver_panel_h() + 6;
}

/* Half-width buttons with an icon in at least one of them line up: icons in one column, labels in
 * the next, also of a button without an icon. Without any icon the labels stay centred. */
enum { HALF_ICON = 20, HALF_ICON_X = 6, HALF_LABEL_X = HALF_ICON_X + HALF_ICON + 6 };
static bool half_buttons_have_icons(int n) {
    for (int i = 0; i < n; i++) {
        char label[RF_BUTTON_LABEL_SIZE] = {0}, icon_key[24] = {0}, path[128];
        uint8_t w_enum = 0, icon_only = 0;
        uint16_t icon_id = 0;
        if (get_active_btn_item(RF_CTYPE_SCREEN_BTN, i, label, sizeof(label), NULL, NULL,
                                icon_key, sizeof(icon_key), &icon_id, &w_enum, &icon_only, NULL) != 0) continue;
        if (w_enum == RF_BTN_WIDTH_HALF && !icon_only &&
            (resolve_button_icon_id(icon_id, path, sizeof(path)) ||
             resolve_button_icon(icon_key, label, path, sizeof(path)))) return true;
    }
    return false;
}

static void draw_half_button(int x, int y, int w, int h, const char *icon, const char *label, bool rtl, int mark_w) {
    if (icon) blit_png_file(rtl ? x + w - HALF_ICON_X - HALF_ICON : x + HALF_ICON_X, y + (h - HALF_ICON) / 2,
                            HALF_ICON, HALF_ICON, icon);
    int room = w - HALF_LABEL_X - 2;
    /* the state's mark is in the top right corner, over the end of a label that fills its room */
    if (mark_w && !rtl && fb_text_width_aa(label, &g_font_main) > room - mark_w) room -= mark_w;
    char fit[RF_BUTTON_LABEL_SIZE];
    if (card_menus()) label = fb_fit_text_aa(fit, sizeof(fit), label, &g_font_main, room);
    ui_label_side(rtl ? x + 2 : x + HALF_LABEL_X, y + 1, room, h - 2, label, &g_font_main, RGB_WHITE, rtl);
}

/* A command's "PowerToggle" as "Power Toggle" where it is too wide for one line, so that it breaks
 * between its words. */
static const char *split_words(char *out, size_t size, const char *label, const font_aa_t *font, int room) {
    if (fb_text_width_aa(label, font) <= room) return label;
    size_t n = 0;
    for (const char *p = label; *p; p++) {
        if (n + 3 > size) return label;
        if (p > label && islower((unsigned char)p[-1]) && isupper((unsigned char)*p)) out[n++] = ' ';
        out[n++] = *p;
    }
    out[n] = 0;
    return out;
}

void render_devices_screen(void) {
    int total = get_active_btn_count(RF_CTYPE_SCREEN_BTN);

    if (total <= 0) {
        if (render_activity_hero()) {
            render_receiver_strip();
            render_gestures_pull_handle();
            return;
        }
        ui_empty(tr(STR_NO_COMMANDS), tr(STR_CONFIGURE_IN_WEBUI), tr(STR_FOR_THIS_ACTIVITY));
        return;
    }

    screen_btn_rect_t rects[MAX_RF_BUTTONS];
    int n = compute_screen_btn_rects(rects, MAX_RF_BUTTONS, NULL);
    if (n > MAX_RF_BUTTONS) n = MAX_RF_BUTTONS;

    list_geom_t g;
    int scroll = list_render_offset(VIEW_DEVICES, &g);
    int clip_bot = g.y + g.view_h;
    uint64_t now = get_monotonic_ms();

    bool half_columns = half_buttons_have_icons(n);
    fb_clip_rows(g.y, clip_bot);
    for (int idx = 0; idx < n; idx++) {
        int x = rects[idx].x;
        int y = rects[idx].y - scroll;
        int w = rects[idx].w;
        int h = rects[idx].h;
        if (y + h <= g.y || y >= clip_bot) continue;

        bool confirming = (g_confirm_pending_btn_ctype == RF_CTYPE_SCREEN_BTN &&
                           g_confirm_pending_btn_idx == idx &&
                           now < g_confirm_pending_btn_deadline_ms);
        bool is_sel = ui_key_focus() && idx == g.sel;

        char label[RF_BUTTON_LABEL_SIZE] = {0};
        char icon_key[24] = {0};
        uint8_t bidx = 0, atype = 1, w_enum = 0, icon_only = 0, confirm = 0;
        uint16_t icon_id = 0;
        get_active_btn_item(RF_CTYPE_SCREEN_BTN, idx, label, sizeof(label), &bidx, &atype,
                            icon_key, sizeof(icon_key), &icon_id, &w_enum, &icon_only, &confirm);
        (void)bidx; (void)atype; (void)confirm;

        unsigned hold_pulse = 0;
        bool is_held = !confirming && screen_btn_is_held(RF_CTYPE_SCREEN_BTN, idx, false, &hold_pulse);
        if (confirming) {
            ui_confirm_key(x, y, w, h);
        } else {
            if (spacious_list() && w_enum == RF_BTN_WIDTH_FULL && !icon_only && g_theme.menus != MENUS_CARDS) {
                if (is_sel || is_held || ui_pressed(x,y,w,h)) fb_fill_rect(x,y,w,h,RGB_CARD_SEL);
                fb_fill_rect(0,y+h,FB_WIDTH,1,RGB_DIVIDER);
            } else if (g_theme.glass_rows) {
                bool active = is_sel || is_held || ui_pressed(x, y, w, h);
                fb_glass_card(x, y + 1, w, h - 2, active ? RGB_CARD_SEL : RGB_CARD);
            } else {
                ui_cell(x, y, w, h, is_sel || is_held, is_held || ui_pressed(x, y, w, h));
            }
            if (is_held) ui_draw_hold_feedback(x, y, w, h, hold_pulse);
        }

        char btn_icon_path[128] = {0};
        bool has_btn_icon = resolve_button_icon_id(icon_id, btn_icon_path, sizeof(btn_icon_path)) ||
                            resolve_button_icon(icon_key, label, btn_icon_path, sizeof(btn_icon_path));

        const char *disp = confirming ? tr(STR_CONFIRM_QUESTION) : label;
        bool rtl = label_is_rtl(disp);
        /* The level goes where a full-width row has nothing else at its right edge: no icon (flat
         * and glass rows) and no chevron (the selected row) */
        bool icon_right = (g_theme.flat_rows || g_theme.glass_rows) && has_btn_icon;
        uint8_t ui_level = RF_UI_LEVEL_NONE;
        uint8_t ui_state = get_active_btn_ui_state(RF_CTYPE_SCREEN_BTN, idx, &ui_level);
        int mark_w = confirming ? 0 : ui_draw_state_mark(x, y, w, h, ui_state, ui_level,
                         w_enum == RF_BTN_WIDTH_FULL && !icon_only && !is_sel && !icon_right && !rtl);
        const font_aa_t *f = &g_font_main;
        uint16_t text_col = confirming ? RGB_YELLOW : RGB_WHITE;

        if (activity_grid() != RF_GRID_DEFAULT) {
            if (!confirming && has_btn_icon && activity_grid() == RF_GRID_3X5) {
                int size = h > 44 ? 36 : h - 8;
                if (blit_png_file(x + (w - size) / 2, y + (h - size) / 2,
                                  size, size, btn_icon_path)) continue;
            }
            if (!confirming && has_btn_icon) {
                if ((activity_grid() == RF_GRID_1X2 || activity_grid() == RF_GRID_2X3 || activity_grid() == RF_GRID_2X4) &&
                    ui_draw_tile(x, y, w, h, btn_icon_path, disp, text_col)) continue;
                /* The icon at the side of its label: 1 x 3, and 2 x 5 whose tiles are too low for both */
                bool small = activity_grid() == RF_GRID_2X5;
                int size = small ? 24 : 36, inset = small ? 6 : 12, text = inset + size + 6;
                if ((small || activity_grid() == RF_GRID_1X3) &&
                    blit_png_file(rtl ? x + w - inset - size : x + inset, y + (h - size) / 2, size, size, btn_icon_path)) {
                    char split[RF_BUTTON_LABEL_SIZE * 2];
                    ui_label(rtl ? x + 4 : x + text, y, w - text - 4, h,
                             split_words(split, sizeof(split), disp, f, w - text - 4), f, text_col, false);
                    continue;
                }
            }
            if (activity_grid() == RF_GRID_1X2) f = &g_font_title;
            ui_label(x + 3, y + 1, w - 6, h - 2, disp, f, text_col, true);
            continue;
        }

        if((g_theme.flat_rows || g_theme.glass_rows) && w_enum==RF_BTN_WIDTH_FULL && !icon_only) {
            char fit[64], caps[128];
            disp = list_caption(caps,sizeof(caps),disp);
            int pad = g_theme.glass_rows ? 10 : 0;
            if (!confirming && has_btn_icon)
                blit_png_file(x + w - 28 - pad, y + (h - 22) / 2, 22, 22, btn_icon_path);
            fb_draw_text_aa(x+5+pad,y+(h-g_font_title.height)/2,
                fb_fit_text_aa(fit,sizeof(fit),disp,&g_font_title,w-40-2*pad-(icon_right ? 0 : mark_w)),confirming?RGB_YELLOW:RGB_WHITE,&g_font_title);
            continue;
        }
        if (!confirming && icon_only && has_btn_icon) {
            int isz = h - 12;
            int max_isz = h >= w ? 48 : 28;
            if (isz > max_isz) isz = max_isz;
            if (blit_png_file(x + (w - isz) / 2, y + (h - isz) / 2, isz, isz, btn_icon_path)) {
                continue;
            }
        }

        if (w_enum == RF_BTN_WIDTH_THIRD) {
            /* Keep the control's direction visible in a narrow key. Use
             * the compact spelling only for an exact built-in volume label. */
            const char *caption = disp;
            if (fb_text_width_aa(caption, f) > w - 6) {
                if (!strcasecmp(disp, "Volume Up") || !strcasecmp(disp, "VolumeUp")) caption = "Vol +";
                if (!strcasecmp(disp, "Volume Down") || !strcasecmp(disp, "VolumeDown")) caption = "Vol -";
            }
            if (h >= w && !confirming && has_btn_icon && ui_draw_tile(x, y, w, h, btn_icon_path, caption, text_col)) continue;
            if (fb_text_width_aa(caption, f) > w - 6) f = g_theme.font_main_base;
            int tw = fb_text_width_aa(caption, f);
            int isz = 20;
            int top = y + (h - isz - f->height) / 2;
            if (!confirming && has_btn_icon && tw <= w - 2 && top >= y &&
                blit_png_file(x + (w - isz) / 2, top, isz, isz, btn_icon_path)) {
                fb_draw_text_aa(x + (w - tw) / 2, top + isz, caption, RGB_WHITE, f);
                continue;
            }
            ui_label(x + 3, y + 1, w - 6, h - 2, caption, f, text_col, true);
        } else if (w_enum == RF_BTN_WIDTH_HALF && half_columns && !confirming) {
            draw_half_button(x, y, w, h, has_btn_icon ? btn_icon_path : NULL, disp, rtl, mark_w);
        } else {
            bool icon_drawn = false;
            if (!confirming && has_btn_icon)
                icon_drawn = blit_png_file(rtl ? x+w-30 : x+(card_menus() ? CARD_INSET : 8), y + (h - 22) / 2, 22, 22, btn_icon_path);
            int tx = icon_drawn ? (x + (card_menus() ? CARD_ICON_TEXT : 36)) : (x + 10);
            int max_tw = (x + w - 8) - tx - mark_w;
            if (rtl) max_tw -= 2; /* match the mirrored 10px text inset */
            if (w_enum == RF_BTN_WIDTH_FULL && is_sel) max_tw -= 14;
            char fit[RF_BUTTON_LABEL_SIZE];
            fb_fit_text_aa(fit, sizeof(fit), disp, f, max_tw > 12 ? max_tw : 12);
            int ty = y + (h - f->height) / 2;
            if (rtl) {
                int right = icon_drawn ? x+w-36 : x+w-10;
                fb_draw_text_aa(right-fb_text_width_aa(fit,f),ty,fit,text_col,f);
            } else {
                ui_label(tx, y + 1, max_tw, h - 2, card_menus() ? fit : disp, f, text_col,
                         w_enum == RF_BTN_WIDTH_HALF && !icon_drawn);
            }
            if (w_enum == RF_BTN_WIDTH_FULL && is_sel && !confirming) {
                fb_draw_text_aa(rtl ? x+8 : x+w-16, y + (h - g_font_title.height) / 2, rtl ? "<" : ">", RGB_CYAN, &g_font_title);
            }
        }
    }
    fb_clip_reset();
    render_scroll_thumb(&g, scroll);
    render_receiver_strip();
    render_gestures_pull_handle(); /* below the last row: the list ends GESTURE_PULL_H above the edge */
}

/* Home Assistant devices (docs/HARMONY_RF_PROTOCOL.md 5.3, discussion #351), not plugin devices
 * with a page: the device list has
 * one "Home Assistant" row after the other devices; in it the groups, by the device's group (its
 * domain) or, as an option, by its area, then a row that switches between the two; in a group its
 * devices. A push without Home Assistant devices leaves the list as it was. */
static const char *ha_key(int dev) {
    const char *k = g_ha_group_by_area ? remote_ha_area(dev) : remote_ha_group(dev);
    return k ? k : "";
}

/* The group the user put the device in (docs/API.md 7.6, RF_MSG_DEV_GROUP), -1 none. Its row in the
 * device list, DEVLIST_GROUP_ROW(group), is where the first of its devices would be; the devices are one
 * level below (g_browse_ha DEVLIST_IN_GROUP), those of Home Assistant too. */
#define DEVLIST_IN_GROUP 3
#define DEVLIST_GROUP_ROW(group) (-2 - (group))

static int user_group(int dev) {
    for (int g = 0; g < g_rf_dev_group_count; g++)
        if (g_rf_dev_groups[g].devices & (1u << dev)) return g;
    return -1;
}

/* The group's first device, -1 when it has none here */
static int user_group_first(int group) {
    for (int d = 0; group >= 0 && d < g_rf_device_count; d++)
        if (user_group(d) == group) return d;
    return -1;
}

/* A device below the "Home Assistant" row; a plugin's with a page stays among the others */
static bool in_ha_list(int dev) {
    return remote_ha_is_device(dev) && !remote_ha_is_plugin(dev) && user_group(dev) < 0;
}

/* The first device of each group, in the order the Hub sent the devices */
static int ha_groups(int *first, int max) {
    int n = 0;
    for (int d = 0; d < g_rf_device_count; d++) {
        if (!in_ha_list(d)) continue;
        int g = 0;
        while (g < n && strcmp(ha_key(first[g]), ha_key(d)) != 0) g++;
        if (g == n && n < max) first[n++] = d;
    }
    return n;
}

static int ha_group_first(int group) {
    int first[MAX_RF_DEVICES];
    int n = ha_groups(first, MAX_RF_DEVICES);
    return group >= 0 && group < n ? first[group] : -1;
}

/* Rows of the device list at a level (as g_browse_ha; at 2 and 3 the devices of group); a row's device,
 * DEVLIST_GROUP_ROW() for a group of the user's, or -1 for the Home Assistant row, a group in it or the
 * switch. The level is an argument: a swipe preview draws another one than the page shown, whose
 * g_browse_* other threads read. */
static int devlist_rows(int level, int group, int *devs, int max) {
    int n = 0;
    if (level == 1) {
        int first[MAX_RF_DEVICES];
        int groups = ha_groups(first, MAX_RF_DEVICES);
        for (int g = 0; g < groups + 1 && n < max; g++) devs[n++] = -1;
        return n;
    }
    if (level == 2) {
        int f = ha_group_first(group);
        for (int d = 0; f >= 0 && d < g_rf_device_count && n < max; d++)
            if (in_ha_list(d) && strcmp(ha_key(d), ha_key(f)) == 0) devs[n++] = d;
        return n;
    }
    if (level == DEVLIST_IN_GROUP) {
        for (int d = 0; group >= 0 && d < g_rf_device_count && n < max; d++)
            if (user_group(d) == group) devs[n++] = d;
        return n;
    }
    bool any_ha = false;
    for (int d = 0; d < g_rf_device_count; d++) {
        int g = user_group(d);
        if (in_ha_list(d)) any_ha = true;
        else if (g >= 0 && user_group_first(g) != d) continue;
        else if (n < max) devs[n++] = g >= 0 ? DEVLIST_GROUP_ROW(g) : d;
    }
    if (any_ha && n < max) devs[n++] = -1;
    return n;
}

static int devlist_dev(int row) {
    int devs[MAX_RF_DEVICES + 1];
    int n = devlist_rows(g_browse_ha, g_browse_ha_group, devs, MAX_RF_DEVICES + 1);
    return row >= 0 && row < n ? devs[row] : -1;
}

/* A device without a row of its own in the first level: its group's, or the Home Assistant one */
static int devlist_row_of(int level, int dev) {
    int devs[MAX_RF_DEVICES + 1];
    if (level == 0 && dev >= 0) {
        if (user_group(dev) >= 0) dev = DEVLIST_GROUP_ROW(user_group(dev));
        else if (remote_ha_is_device(dev) && !remote_ha_is_plugin(dev)) dev = -1;
    }
    int n = devlist_rows(level, g_browse_ha_group, devs, MAX_RF_DEVICES + 1);
    for (int i = 0; i < n; i++) if (devs[i] == dev) return i;
    return 0;
}

/* The device list's rows (the first level, as a swipe preview draws it) */
int device_list_count(void) {
    int devs[MAX_RF_DEVICES + 1];
    return devlist_rows(0, 0, devs, MAX_RF_DEVICES + 1);
}

/* The options of a Home Assistant select, one level below its device's page: the select's command
 * index, or -1. Its device and name are kept too: a push may move the indexes. */
static int s_opt_cmd = -1;
static char s_opt_dev[sizeof(((rf_device_t *)0)->id)];
static char s_opt_name[sizeof(((rf_dev_cmd_t *)0)->name)];
static int s_page_scroll; /* the device page's scroll under the options */

int browser_options_cmd(void) {
    return g_browse_dev >= 0 ? s_opt_cmd : -1;
}

/* The select whose options are shown; NULL when the page no longer has it */
static const rf_dev_cmd_t *options_select(void) {
    int cmd = browser_options_cmd();
    if (cmd < 0 || g_browse_dev >= g_rf_device_count || strcmp(g_rf_devices[g_browse_dev].id, s_opt_dev) != 0) return NULL;
    for (int i = 0; i < g_rf_dev_cmd_count; i++) {
        const rf_dev_cmd_t *c = &g_rf_dev_cmds[i];
        if (c->dev_idx == g_browse_dev && c->cmd_idx == cmd)
            return strcmp(c->name, s_opt_name) == 0 && remote_ha_kind(g_browse_dev, cmd) == RF_HA_KIND_SELECT ? c : NULL;
    }
    return NULL;
}

/* A list below a heading: a device's commands, the options of one of its selects, or a level of
 * the Home Assistant devices */
bool device_browser_in_sub(void) {
    return g_browse_dev >= 0 || g_browse_ha > 0;
}

/* The scroll key of the list shown (remote_ui_scroll.c): one per device and per level */
int browser_geom_key(void) {
    if (browser_options_cmd() >= 0) return 700 + browser_options_cmd();
    if (g_browse_dev >= 0) return 10 + g_browse_dev;
    return 400 + g_browse_ha * 64 + (g_browse_ha >= 2 ? g_browse_ha_group : 0);
}

static bool ha_is_slider(const rf_dev_cmd_t *c) {
    return remote_ha_is_device(g_browse_dev) && remote_ha_kind(g_browse_dev, c->cmd_idx) == RF_HA_KIND_SLIDER;
}

/* The command at row n of the browsed device's page. A Home Assistant slider takes two rows, one
 * tall card: room for its label over the track, and a drag that ends low does not land on the next
 * command; *lower is set on its second row. A Home Assistant page with an order chosen on the Hub
 * keeps it; any other shows its sliders first, so the one control that needs room is never the row
 * cut off at the bottom. The order is this remote's only, the Hub's command indexes stay as they are. */
static const rf_dev_cmd_t *page_row(int n, bool *lower) {
    bool sliders_first = remote_ha_is_device(g_browse_dev) && !remote_ha_own_order(g_browse_dev);
    *lower = false;
    if (n < 0) return NULL;
    for (int pass = sliders_first ? 0 : 1; pass < 2; pass++) {
        for (int i = 0; i < g_rf_dev_cmd_count; i++) {
            const rf_dev_cmd_t *c = &g_rf_dev_cmds[i];
            if (c->dev_idx != g_browse_dev) continue;
            bool slider = ha_is_slider(c);
            if (sliders_first && slider != (pass == 0)) continue;
            *lower = slider && n == 1;
            if (n == 0 || *lower) return c;
            n -= slider ? 2 : 1;
        }
    }
    return NULL;
}

/* Row n is the second one of a slider */
static bool ha_gap_row(int n) {
    bool lower;
    page_row(n, &lower);
    return lower;
}

/* The browsed device's n-th command row; NULL for the lower half of a slider's card */
static const rf_dev_cmd_t *page_cmd(int n) {
    bool lower;
    const rf_dev_cmd_t *c = page_row(n, &lower);
    return lower ? NULL : c;
}

static int page_row_span(int n) {
    const rf_dev_cmd_t *c = page_cmd(n);
    return c && ha_is_slider(c) ? 2 : 1;
}

int browser_row_span(int n) {
    return browser_options_cmd() >= 0 ? 1 : page_row_span(n);
}

/* The browsed device's own rows, also while the options of one of its selects are shown */
static int page_item_count(void) {
    int n = 0;
    for (int i = 0; i < g_rf_dev_cmd_count; i++) {
        if (g_rf_dev_cmds[i].dev_idx == g_browse_dev) n += ha_is_slider(&g_rf_dev_cmds[i]) ? 2 : 1;
    }
    return n;
}

int browser_item_count(void) {
    if (g_browse_dev < 0) {
        int devs[MAX_RF_DEVICES + 1];
        return devlist_rows(g_browse_ha, g_browse_ha_group, devs, MAX_RF_DEVICES + 1);
    }
    if (browser_options_cmd() < 0) return page_item_count();
    return options_select() ? remote_ha_option_count(g_browse_dev, browser_options_cmd()) : 0;
}

const rf_dev_cmd_t *browser_cmd(int n) {
    return browser_options_cmd() >= 0 ? NULL : page_cmd(n);
}

/* Fit whole command rows between the back heading and the bottom edge. */
int browser_row_height(void) {
    int h = ui_list_row_h();
    if (!device_browser_in_sub() || card_menus()) return h;
    int available = FB_HEIGHT - SETTINGS_LIST_Y - 6 + LIST_ROW_GAP;
    int rows = available / (h + LIST_ROW_GAP);
    return rows > 0 ? available / rows - LIST_ROW_GAP : h;
}

int browser_page_size(void) {
    int p = ui_list_page_size();
    return device_browser_in_sub() ? (p > 1 ? p - 1 : 1) : p;
}

/* Room between the back heading and a slider in the page's first row: a touch meant for Back that
 * lands low falls on no row */
#define HA_SLIDER_TOP_GAP 16

static int page_list_y(void) {
    return SETTINGS_LIST_Y + receiver_page_h() + (page_row_span(0) > 1 ? HA_SLIDER_TOP_GAP : 0);
}

int browser_list_y(void) {
    if (!device_browser_in_sub()) return UI_CONTENT_Y;
    return browser_options_cmd() >= 0 ? SETTINGS_LIST_Y : page_list_y();
}

/* A command's name as the page shows it: words run together are spaced ("VolumeDown" "Volume Down",
 * "HDMIInput" "HDMI Input", "Input2" "Input 2"); a lone lower-case letter before capitals stays
 * ("eARC", "iPhone"), as do "3D" and "2Ch/Multi". The command sent is still the name. */
static void browser_label(const char *name, char *out, size_t size) {
    size_t o = 0;
    if (!out || size == 0) return;
    for (size_t i = 0; name && name[i] && o + 2 < size; i++) {
        char c = name[i], p = i > 0 ? name[i - 1] : 0, n = name[i + 1];
        bool lower_run = i >= 2 && islower((unsigned char)p) && islower((unsigned char)name[i - 2]);
        bool space = false;
        if (c == '_') { c = ' '; }
        else if (isupper((unsigned char)c) && lower_run) space = true;                 /* volumeDown */
        else if (isupper((unsigned char)c) && isupper((unsigned char)p) && islower((unsigned char)n) &&
                 i >= 2 && isupper((unsigned char)name[i - 2])) space = true;          /* HDMIInput */
        else if (isdigit((unsigned char)c) && lower_run) space = true;                 /* Input2 */
        if (space && o > 0 && out[o - 1] != ' ') out[o++] = ' ';
        out[o++] = c;
    }
    out[o] = '\0';
}

#define BROWSER_X (card_menus() ? CARD_X : 8)

/* The screen showing the activity card a device was opened from, or -1 */
static int s_card_view = -1;
static int s_parent_scroll;
static int s_top_scroll; /* the device list's scroll under the Home Assistant levels */

ui_view_t device_browser_parent(void) {
    return s_card_view >= 0 && browser_options_cmd() < 0 ? (ui_view_t)s_card_view : VIEW_DEVICE_BROWSER;
}

/* A pending "Press again to confirm" belongs to the entry that asked: once the selection moves,
 * another entry is sent, or the page is left, OK no longer sends it */
static void device_confirm_drop(void) {
    if (g_confirm_pending_btn_ctype != 0xFE) return;
    g_confirm_pending_btn_ctype = 0;
    g_confirm_pending_btn_idx = -1;
    g_confirm_pending_btn_deadline_ms = 0;
    show_notice(NULL, 0);
}

/* The value of a Home Assistant slider or select that waits for its second press, -1: none */
static long s_confirm_value = -1;
static uint32_t s_confirm_sync; /* the push the question was asked after: another may change what the value means */

/* Row n of the device page, or of the options of one of its selects, asks "Confirm?" now */
static bool device_confirm_pending(int n) {
    return g_confirm_pending_btn_ctype == 0xFE && g_confirm_pending_btn_idx == ((g_browse_dev << 8) | n) &&
           s_confirm_sync == (uint32_t)g_sync_start_ms && get_monotonic_ms() < g_confirm_pending_btn_deadline_ms;
}

/* Row n asks "Confirm?" for 4 s, with the value it waits to send */
static void device_confirm_ask(int n, long value) {
    s_confirm_value = value;
    s_confirm_sync = (uint32_t)g_sync_start_ms;
    g_confirm_pending_btn_ctype = 0xFE;
    g_confirm_pending_btn_idx = (g_browse_dev << 8) | n;
    g_confirm_pending_btn_deadline_ms = get_monotonic_ms() + 4000;
    g_screen_dirty = true;
}

/* A press of a Confirm entry: true when it is the second one, else the row asks */
static bool device_confirm_pass(int n, long value) {
    if (device_confirm_pending(n)) {
        device_confirm_drop();
        return true;
    }
    device_confirm_ask(n, value);
    show_notice(tr(STR_PRESS_AGAIN_TO_CONFIRM), 3000);
    return false;
}

void open_device_browser(void) {
    ui_clear_activity_confirm();
    device_confirm_drop(); /* every way back to a device page comes through here or below */
    g_current_view = VIEW_DEVICE_BROWSER;
    g_browse_dev = -1;
    g_browse_sel = 0;
    g_browse_ha = 0;
    s_opt_cmd = -1;
    s_card_view = -1;
    s_parent_scroll = 0;
}

/* The options of a select of the device page, the one it shows selected for the keys */
static void options_open(const rf_dev_cmd_t *c) {
    device_confirm_drop(); /* OK confirms a row of the device page, not of this list */
    int shown = remote_ha_key_base(g_browse_dev, c->cmd_idx);
    s_page_scroll = list_scroll_offset();
    g_browse_sel = shown >= 0 && shown < remote_ha_option_count(g_browse_dev, c->cmd_idx) ? shown : 0;
    snprintf(s_opt_dev, sizeof(s_opt_dev), "%s", g_rf_devices[g_browse_dev].id);
    snprintf(s_opt_name, sizeof(s_opt_name), "%s", c->name);
    s_opt_cmd = c->cmd_idx;
    /* the option shown is a whole row, also where a screen is not a number of whole rows */
    list_geom_t g;
    if (!list_geometry(&g)) return;
    int top = g.sel * g.row_pitch, scroll = list_scroll_offset();
    if (top < scroll || top + g.row_pitch - LIST_ROW_GAP > scroll + g.view_h) list_scroll_to(top - g.row_pitch);
}

/* The row of the device page the options were opened from */
static int options_page_row(void) {
    int n = page_item_count();
    for (int i = 0; i < n; i++) {
        const rf_dev_cmd_t *c = page_cmd(i);
        if (c && c->cmd_idx == s_opt_cmd) return i;
    }
    return 0;
}

static void options_close(void) {
    g_browse_sel = options_page_row();
    s_opt_cmd = -1;
    list_scroll_to(s_page_scroll);
}

void open_device_from_card(int dev) {
    if (dev < 0 || dev >= g_rf_device_count) return;
    device_confirm_drop();
    s_card_view = (int)g_current_view;
    s_opt_cmd = -1;
    g_current_view = VIEW_DEVICE_BROWSER;
    g_browse_dev = dev;
    g_browse_sel = 0;
    g_browse_ha = 0;
}

/* The device list's row under the page shown: the device's, its group's, or the Home Assistant row */
int device_list_parent_row(void) {
    return devlist_row_of(0, g_browse_ha == DEVLIST_IN_GROUP ? DEVLIST_GROUP_ROW(g_browse_ha_group)
                             : g_browse_ha > 0 ? -1 : g_browse_dev);
}

/* From a select's options back to its device; from a device to the card it was opened from, or to
 * the list it was opened from; from a Home Assistant group to the groups, from those and from a group
 * of the user's to the device list */
void device_browser_back(void) {
    device_confirm_drop();
    if (browser_options_cmd() >= 0) {
        options_close();
    } else if (g_browse_dev >= 0 && s_card_view >= 0) {
        g_current_view = (ui_view_t)s_card_view;
        g_browse_dev = -1;
        s_card_view = -1;
    } else if (g_browse_dev >= 0) {
        int dev = g_browse_dev;
        g_browse_dev = -1;
        g_browse_sel = devlist_row_of(g_browse_ha, dev);
        list_scroll_to(s_parent_scroll);
    } else if (g_browse_ha == 2) {
        g_browse_ha = 1;
        g_browse_sel = g_browse_ha_group;
    } else if (g_browse_ha == 1 || g_browse_ha == DEVLIST_IN_GROUP) {
        g_browse_sel = device_list_parent_row();
        g_browse_ha = 0;
        list_scroll_to(s_top_scroll);
    }
}

int device_list_parent_scroll(void) {
    return g_browse_ha > 0 ? s_top_scroll : s_parent_scroll;
}

void device_browser_move(int delta) {
    int n = browser_item_count();
    device_confirm_drop();
    if (n <= 0) return;
    g_browse_sel = ((g_browse_sel + delta) % n + n) % n;
    /* the keys step over the lower half of a Home Assistant slider's card */
    if (g_browse_dev >= 0 && browser_options_cmd() < 0 && ha_gap_row(g_browse_sel))
        g_browse_sel = ((g_browse_sel + (delta < 0 ? -1 : 1)) % n + n) % n;
}

static void device_browser_send_cmd(int n, uint8_t dev_flags) {
    if (g_browse_dev < 0 || g_browse_dev >= g_rf_device_count) return;
    const rf_dev_cmd_t *c = browser_cmd(n);
    if (!c || g_rf_fd < 0) return;
    device_confirm_drop(); /* a tap, hold or OK that sends: no earlier question stays open */
    remote_ha_command_follows(g_browse_dev);
    uint8_t payload[25] = {0};
    memcpy(payload, g_rf_devices[g_browse_dev].id, strnlen(g_rf_devices[g_browse_dev].id, 4));
    payload[4] = c->cmd_idx;
    memcpy(&payload[5], c->name, strnlen(c->name, 20));
    int ir_value = (dev_flags & RF_DEV_CMD_FLAG_PRESS) ? 1 : (dev_flags & RF_DEV_CMD_FLAG_HOLD) ? 2 :
                   (dev_flags & RF_DEV_CMD_FLAG_RELEASE) ? 0 : -1;
    dev_flags |= remote_ir_device_cmd(g_rf_devices[g_browse_dev].id, c->cmd_idx, ir_value);
    rf_frame_t f;
    rf_build_frame(&f, g_remote_slot, RF_MSG_DEVICE_CMD_INDEX, ++g_tx_seq, dev_flags, payload, sizeof(payload));
    rf_send_frame(&f);
    printf("[*] RF TX DEVICE_CMD_INDEX: dev=%s idx=%d flags=0x%02X cmd=%s\n",
           g_rf_devices[g_browse_dev].id, c->cmd_idx, dev_flags, c->name);
}


/* A key's step on a slider, in thousandths (docs/HARMONY_RF_PROTOCOL.md 5.3) */
#define HA_SLIDER_STEP 250
#define HA_VOLUME_STEP 50

#define HA_HUE_STEPS 12 /* a key goes round the colours in as many steps */
#define HA_VOLUME_DRAG_MAX 300 /* thousandths one drag may add to a volume */
#define HA_OPTION_MARK 18 /* the round mark before a select's option */

/* The colour of a light's white (warm to cold) or colour (once round the circle) at v, 0..1000 */
static uint16_t ha_band_color(uint8_t field, int v) {
    static const uint16_t white[] = { 0xFCA7, 0xFF7A, 0x963F };
    static const uint16_t hue[] = { 0xF800, 0xFFE0, 0x07E0, 0x07FF, 0x001F, 0xF81F, 0xF800 };
    const uint16_t *stops = field == RF_HA_FIELD_HUE ? hue : white;
    int spans = field == RF_HA_FIELD_HUE ? 6 : 2;
    int at = v * spans, i = at / RF_HA_SLIDER_SCALE;
    if (i >= spans) return stops[spans];
    return fb_mix(stops[i], stops[i + 1], (unsigned)((at - i * RF_HA_SLIDER_SCALE) * 32 / RF_HA_SLIDER_SCALE));
}

/* The track of a light's white or colour: the colours it can take. fb_round() draws the smooth edge
 * of its round ends, the columns go over what lies inside. */
static void ha_draw_band(uint8_t field, int x, int y, int w, int h) {
    int r = h / 2;
    uint16_t first = ha_band_color(field, 0), last = ha_band_color(field, RF_HA_SLIDER_SCALE);
    fb_round(x, y, h, h, r, first, first);
    fb_round(x + w - h, y, h, h, r, last, last);
    for (int i = 0; i < w; i++) {
        int in = i < w - 1 - i ? i : w - 1 - i, cut = 0;
        int dx = in < r ? 2 * (r - in) - 1 : 0;
        while (in < r && cut < r && 4 * r * r - dx * dx - (2 * (r - cut) - 1) * (2 * (r - cut) - 1) < 4 * r) cut++;
        fb_fill_rect(x + i, y + cut, 1, h - 2 * cut, ha_band_color(field, i * RF_HA_SLIDER_SCALE / (w - 1)));
    }
}

/* The slider's value (0..RF_HA_SLIDER_SCALE) at a point x of a command row */
static long ha_slider_value_at(int x) {
    long v = (long)(x - HA_TRACK_X) * RF_HA_SLIDER_SCALE / HA_TRACK_W;
    return v < 0 ? 0 : (v > RF_HA_SLIDER_SCALE ? RF_HA_SLIDER_SCALE : v);
}

/* A touch that starts anywhere on a Home Assistant slider and moves sideways drags the slider, not
 * the page: a small screen leaves no room to aim at the knob, and a miss would leave the page. Only
 * the left edge is left to the swipe that goes Back; the track starts after it, so the knob is never there.
 * The value moves by the distance dragged from the one shown, so it never jumps to the finger, and
 * goes out once, on the lift; one drag adds at most HA_VOLUME_DRAG_MAX to a volume, so a swipe
 * taken for one is never full volume. A touch that moves up or down first is left to the list. */
static struct {
    bool armed, active;
    bool dead;       /* something came over the page: the touch goes on, no value goes out */
    bool volume;     /* its state field is the volume */
    int idx, down_x, down_y, x;
    int base;        /* the value shown when the drag began, -1: not known */
    char dev_id[sizeof(((rf_device_t *)0)->id)]; /* what the finger took: a push may move the indexes */
    rf_dev_cmd_t cmd;
} s_ha_drag;
static long s_ha_dragged = -1; /* the value a drag ended at: a plain tap on a slider sends none */

/* The value with the finger at x. While none is known: the point of the track itself, for a volume
 * -1, nothing to send (as from a key) */
static long ha_drag_value(int x) {
    if (s_ha_drag.base < 0) return s_ha_drag.volume ? -1 : ha_slider_value_at(x);
    long v = s_ha_drag.base + (long)(x - s_ha_drag.down_x) * RF_HA_SLIDER_SCALE / HA_TRACK_W;
    if (s_ha_drag.volume && v > s_ha_drag.base + HA_VOLUME_DRAG_MAX) v = s_ha_drag.base + HA_VOLUME_DRAG_MAX;
    return v < 0 ? 0 : (v > RF_HA_SLIDER_SCALE ? RF_HA_SLIDER_SCALE : v);
}

/* Row idx still is the slider the finger took */
static bool ha_drag_same(void) {
    if (g_current_view != VIEW_DEVICE_BROWSER || g_browse_dev < 0 || g_browse_dev >= g_rf_device_count) return false;
    const rf_dev_cmd_t *c = browser_cmd(s_ha_drag.idx);
    return c && c->cmd_idx == s_ha_drag.cmd.cmd_idx && strcmp(c->name, s_ha_drag.cmd.name) == 0 &&
           strcmp(g_rf_devices[g_browse_dev].id, s_ha_drag.dev_id) == 0 &&
           remote_ha_kind(g_browse_dev, c->cmd_idx) == RF_HA_KIND_SLIDER;
}

/* The value row idx's slider shows: one that waits for its second press, else the state's */
static int ha_slider_shown(int idx, const rf_dev_cmd_t *c) {
    if (device_confirm_pending(idx) && s_confirm_value >= 0) return (int)s_confirm_value;
    return remote_ha_value(g_browse_dev, c->cmd_idx);
}

void ha_slider_touch_down(int x, int y) {
    memset(&s_ha_drag, 0, sizeof(s_ha_drag));
    if (page_covered() || g_browse_dev >= g_rf_device_count) return;
    if (g_current_view != VIEW_DEVICE_BROWSER || g_browse_dev < 0 || !remote_ha_is_device(g_browse_dev) ||
        browser_options_cmd() >= 0 || remote_ha_device_away(g_browse_dev) || x < HA_BACK_EDGE) return;
    int idx = list_item_at(x, y);
    if (ha_gap_row(idx)) idx--; /* the lower half of the slider's card */
    const rf_dev_cmd_t *c = idx >= 0 ? browser_cmd(idx) : NULL;
    remote_ha_range_t range;
    if (!c || remote_ha_kind(g_browse_dev, c->cmd_idx) != RF_HA_KIND_SLIDER ||
        remote_ha_range(g_browse_dev, c->cmd_idx, &range)) return; /* a thermostat's target has buttons */
    s_ha_drag.armed = true;
    s_ha_drag.volume = remote_ha_field(g_browse_dev, c->cmd_idx) == RF_HA_FIELD_VOLUME;
    s_ha_drag.idx = idx;
    s_ha_drag.down_x = s_ha_drag.x = x;
    s_ha_drag.down_y = y;
    s_ha_drag.cmd = *c;
    snprintf(s_ha_drag.dev_id, sizeof(s_ha_drag.dev_id), "%s", g_rf_devices[g_browse_dev].id);
}

bool ha_slider_touch_move(int x, int y) {
    if (!s_ha_drag.armed) return false;
    if (page_covered()) {
        if (!s_ha_drag.active) s_ha_drag.armed = false;
        s_ha_drag.dead = true;
    }
    if (!s_ha_drag.armed || s_ha_drag.dead) return s_ha_drag.active;
    int dx = x - s_ha_drag.down_x, dy = y - s_ha_drag.down_y;
    if (!s_ha_drag.active) {
        if (abs(dy) > touch_tap_slop() && abs(dy) >= abs(dx)) { /* the list's */
            s_ha_drag.armed = false;
            return false;
        }
        if (abs(dx) <= touch_tap_slop() / 2 || abs(dx) * 2 < abs(dy) * 3) return false;
        s_ha_drag.active = true;
        s_ha_drag.base = ha_slider_shown(s_ha_drag.idx, &s_ha_drag.cmd);
        ui_press_cancel();
        list_scroll_cancel();
    }
    if (s_ha_drag.x != x) g_screen_dirty = true;
    s_ha_drag.x = x;
    return true;
}

bool ha_slider_touch_up(int x) {
    bool active = s_ha_drag.active;
    bool send = active && !s_ha_drag.dead && !page_covered() && ha_drag_same();
    int idx = s_ha_drag.idx;
    long value = active ? ha_drag_value(x) : -1;
    memset(&s_ha_drag, 0, sizeof(s_ha_drag));
    if (!active) return false;
    g_screen_dirty = true;
    if (send) {
        s_ha_dragged = value;
        device_browser_activate_at(idx, x);
        s_ha_dragged = -1;
    }
    return true;
}

void ha_slider_touch_cancel(void) {
    memset(&s_ha_drag, 0, sizeof(s_ha_drag));
}

/* Which button of a thermostat's target is at x: -1 the "-", 1 the "+", 0 none */
static int ha_temp_button(int x) {
    return x < HA_TEMP_SIDE ? -1 : x >= FB_WIDTH - HA_TEMP_SIDE ? 1 : 0;
}

/* A press on a thermostat's target: its buttons, or a key as its "+", go a step on from the value
 * shown, which goes out once no press followed for a second; nothing while it is not known. With
 * Confirm the value waits, shown, for a press between the buttons or of OK. */
static void ha_temp_press(const rf_dev_cmd_t *c, int n, int x, const remote_ha_range_t *range) {
    int dev = g_browse_dev, way = x < 0 ? 1 : ha_temp_button(x);
    bool asking = device_confirm_pending(n);
    if (asking && (x < 0 || !way)) {
        long v = s_confirm_value;
        device_confirm_drop();
        if (v >= 0 && !remote_ha_send_value(dev, c->cmd_idx, c->name, RF_HA_KIND_SLIDER, (unsigned)v))
            show_notice(tr(STR_HA_NOT_SENT), 3000);
        return;
    }
    int shown = ha_slider_shown(n, c);
    if (!way || shown < 0) return;
    int v = remote_ha_range_step(range, shown, way);
    if (v == shown && !asking) return;
    if (!asking) device_confirm_drop(); /* another entry's question */
    if (c->flags & RF_BTN_FLAG_CONFIRM) device_confirm_ask(n, v);
    else remote_ha_send_later(dev, c->cmd_idx, c->name, (unsigned)v);
}

/* A Home Assistant command of the browsed device (docs/HARMONY_RF_PROTOCOL.md 5.3): a slider takes
 * the value a drag ended at (a tap, x >= 0, sends nothing), or from a key (x < 0) a step more, a
 * volume a small one that ends at full, and nothing while its value is not known (a light's white or
 * colour then starts at 0); a select opens the list of its options, or from a key takes the next
 * one; a thermostat's target has its own (ha_temp_press). With Confirm the value waits, shown, for a
 * second press of row n. Returns true when handled here; buttons and switches go on as any command. */
static bool ha_activate(const rf_dev_cmd_t *c, int n, int x) {
    int dev = g_browse_dev;
    if (!remote_ha_is_device(dev)) return false;
    if (remote_ha_device_away(dev)) {
        show_notice(tr(STR_HA_AWAY), 3000);
        return true;
    }
    uint8_t kind = remote_ha_kind(dev, c->cmd_idx);
    if (kind == RF_HA_KIND_BUTTON || kind == RF_HA_KIND_SWITCH) return false;
    remote_ha_range_t range;
    if (remote_ha_range(dev, c->cmd_idx, &range)) {
        ha_temp_press(c, n, x, &range);
        g_screen_dirty = true;
        return true;
    }
    int base = remote_ha_key_base(dev, c->cmd_idx);
    long v = -1; /* nothing to send */
    if ((kind == RF_HA_KIND_SLIDER || x < 0) && s_ha_dragged < 0 && device_confirm_pending(n)) {
        v = s_confirm_value; /* the second press: the value asked for */
    } else if (kind == RF_HA_KIND_SLIDER) {
        if (x >= 0) {
            /* a tap sends nothing: the slider moves only when dragged (a missed Back) */
            v = s_ha_dragged;
        } else if (remote_ha_field(dev, c->cmd_idx) == RF_HA_FIELD_VOLUME) {
            /* a key never jumps to full volume or to silence: nothing when the volume is not known */
            int shown = remote_ha_value(dev, c->cmd_idx);
            if (shown >= 0 && shown < RF_HA_SLIDER_SCALE) v = shown + HA_VOLUME_STEP;
            if (v > RF_HA_SLIDER_SCALE) v = RF_HA_SLIDER_SCALE;
        } else if (remote_ha_field(dev, c->cmd_idx) == RF_HA_FIELD_HUE) {
            /* the next of the steps round the circle, from the first when no colour is known; the one
             * sent comes back a little off */
            int step = base < 0 ? 0 : ((base + HA_COLOR_ROUNDING) * HA_HUE_STEPS / RF_HA_SLIDER_SCALE + 1) % HA_HUE_STEPS;
            v = (step * RF_HA_SLIDER_SCALE + HA_HUE_STEPS / 2) / HA_HUE_STEPS;
        } else if (remote_ha_field(dev, c->cmd_idx) == RF_HA_FIELD_COLOR_TEMP) {
            /* from the warmest when no white is known, and again after the coldest, which comes back a
             * little off too */
            v = base < 0 || base >= RF_HA_SLIDER_SCALE - HA_COLOR_ROUNDING ? 0 : base + HA_SLIDER_STEP;
            if (v > RF_HA_SLIDER_SCALE) v = RF_HA_SLIDER_SCALE;
        } else if (base >= 0) { /* not known: 0 could switch off a light that is on */
            v = base >= RF_HA_SLIDER_SCALE ? 0 : base + HA_SLIDER_STEP;
            if (v > RF_HA_SLIDER_SCALE) v = RF_HA_SLIDER_SCALE;
        }
    } else if (kind == RF_HA_KIND_SELECT) {
        int count = remote_ha_option_count(dev, c->cmd_idx);
        if (count > 0 && x >= 0) options_open(c);
        else if (count > 0) v = (base + 1) % count;
    }
    if (v >= 0 && (c->flags & RF_BTN_FLAG_CONFIRM) && !device_confirm_pass(n, v)) return true;
    if (v >= 0) device_confirm_drop(); /* as any entry that sends: no earlier question stays open */
    if (v >= 0 && !remote_ha_send_value(dev, c->cmd_idx, c->name, kind, (unsigned)v))
        show_notice(tr(STR_HA_NOT_SENT), 3000);
    /* another kind: shown, not sent (5.3) */
    g_screen_dirty = true;
    return true;
}

/* An option of the select shown was chosen: it is sent, and its row on the device page shows it */
static void options_choose(int opt) {
    const rf_dev_cmd_t *c = options_select();
    if (!c) return;
    if (remote_ha_device_away(g_browse_dev)) {
        show_notice(tr(STR_HA_AWAY), 3000);
        return;
    }
    if ((c->flags & RF_BTN_FLAG_CONFIRM) && !device_confirm_pass(opt, -1)) return;
    if (!remote_ha_send_value(g_browse_dev, c->cmd_idx, c->name, RF_HA_KIND_SELECT, (unsigned)opt))
        show_notice(tr(STR_HA_NOT_SENT), 3000);
    options_close();
    g_screen_dirty = true;
}

void device_browser_activate(int n) {
    device_browser_activate_at(n, -1);
}

/* Open a device from the list, or send the chosen command to the Hub; x: the touched point, -1
 * from a key */
void device_browser_activate_at(int n, int x) {
    if (n < 0 || n >= browser_item_count()) return;
    if (browser_options_cmd() >= 0) {
        options_choose(n);
        return;
    }
    if (g_browse_dev >= 0 && ha_gap_row(n)) n--; /* the lower half of a slider's card */
    g_browse_sel = n;
    if (g_browse_dev < 0) {
        int dev = devlist_dev(n);
        if (dev >= 0) {
            s_parent_scroll = list_scroll_offset();
            s_opt_cmd = -1;
            g_browse_dev = dev;
            g_browse_sel = 0;
        } else if (dev <= DEVLIST_GROUP_ROW(0)) {
            s_top_scroll = list_scroll_offset();
            g_browse_ha_group = DEVLIST_GROUP_ROW(dev);
            list_group_opened(DEVLIST_IN_GROUP);
            g_browse_ha = DEVLIST_IN_GROUP;
            g_browse_sel = 0;
        } else if (g_browse_ha == 0) {
            s_top_scroll = list_scroll_offset();
            g_browse_ha = 1;
            g_browse_sel = 0;
        } else if (g_browse_ha == 1 && n == browser_item_count() - 1) {
            g_ha_group_by_area = !g_ha_group_by_area;
            g_browse_sel = browser_item_count() - 1; /* the groups change, the switch stays selected */
            save_settings_conf();
        } else if (g_browse_ha == 1) {
            g_browse_ha_group = n;
            list_group_opened(2);
            g_browse_ha = 2;
            g_browse_sel = 0;
        }
        return;
    }
    const rf_dev_cmd_t *c = browser_cmd(n);
    if (c && ha_activate(c, n, x)) return;
    if (c && (c->flags & RF_BTN_FLAG_CONFIRM) && !device_confirm_pass(n, -1)) return;
    device_browser_send_cmd(n, 0);
}

/* OK confirms a device-page entry that asks "Press again to confirm": true when one was pending
 * (and is now sent), whatever the Physical Nav and touch settings (docs/REMOTE.md, Confirm) */
bool device_browser_ok_confirm(void) {
    if (g_current_view != VIEW_DEVICE_BROWSER || g_browse_dev < 0) return false;
    if (g_confirm_pending_btn_idx < 0 || !device_confirm_pending(g_confirm_pending_btn_idx & 0xFF)) return false;
    device_browser_activate(g_confirm_pending_btn_idx & 0xFF);
    return true;
}

/* The "Home Assistant" row's icon: Logitech's home control image of the remote's own assets */
static const char *ha_home_icon(void) {
    /* the icon chosen on the Hub for the row wins (RF_MSG_HA_BRIDGE) */
    static char chosen[128];
    if (resolve_button_icon_id(remote_ha_icon(0), chosen, sizeof(chosen))) return chosen;
    return "/opt/luadraws/appscommon/asset/notification/home.png";
}

/* A Home Assistant group's name: the area, or the domain with a capital ("light" "Light") */
static void ha_group_label(int first_dev, char *out, size_t size) {
    const char *k = first_dev >= 0 ? ha_key(first_dev) : "";
    if (!k[0]) {
        snprintf(out, size, "%s", g_ha_group_by_area ? tr(STR_HA_NO_AREA) : tr(STR_HOME_ASSISTANT));
        return;
    }
    snprintf(out, size, "%s", k);
    if (!g_ha_group_by_area && out[0] >= 'a' && out[0] <= 'z') out[0] = (char)(out[0] - 'a' + 'A');
    for (char *c = out; !g_ha_group_by_area && *c; c++) if (*c == '_') *c = ' ';
}

static bool device_icon(int dev, char *out, size_t size) {
    if (dev < 0) return false; /* a group whose devices a push takes away while the list is drawn */
    return resolve_device_icon_ha(g_rf_devices[dev].icon_id, g_rf_devices[dev].icon, g_rf_devices[dev].name,
                                  g_rf_devices[dev].id, remote_ha_group(dev), out, size);
}

static bool device_away(int dev) {
    return remote_ha_is_device(dev) && remote_ha_device_away(dev);
}

/* No device of the group can be reached: its row is greyed as theirs are */
static bool user_group_away(int group) {
    for (int d = 0; d < g_rf_device_count; d++)
        if (user_group(d) == group && !device_away(d)) return false;
    return true;
}

/* One row of a device list: a device (its icon and name), or a row that opens a list (dev < 0:
 * label), with its chevron */
static void device_list_row(int dev, const char *label, const char *row_icon, int y, int card_h, bool is_sel,
                            bool pressed, bool divider, bool chevron) {
    if (g_theme.glass_rows) fb_glass_card(6, y + 1, FB_WIDTH - 12, card_h - 2, (is_sel || pressed) ? RGB_CARD_SEL : RGB_CARD);
    else ui_row(BROWSER_X, y, FB_WIDTH - 2 * BROWSER_X, card_h, is_sel, pressed, divider);
    const bool card = card_menus();
    const int icon_x = card ? CARD_X + CARD_INSET : 10;
    bool has_icon = false;
    if (dev >= 0) label = g_rf_devices[dev].name;
    int icon_size = card ? CARD_ICON : ui_row_icon_size_beside(32, card_h, label, ui_device_font(), FB_WIDTH - 22 - 49);
    int icon_y = y + (card_h - icon_size) / 2;
    if (dev >= 0) {
        char dev_icon_path[128] = {0};
        /* a Home Assistant device the Hub says is off: its icon greyed and faded (5.3) */
        bool off = remote_ha_power(dev) == 0;
        has_icon = device_icon(dev, dev_icon_path, sizeof(dev_icon_path)) &&
                   (off ? blit_png_file_faded(icon_x, icon_y, icon_size, icon_size, dev_icon_path)
                        : blit_png_file(icon_x, icon_y, icon_size, icon_size, dev_icon_path));
    } else if (row_icon && row_icon[0]) {
        /* a Home Assistant level: a group's square icon as a device's; the stock home image
           (108x88) kept in proportion */
        if (strstr(row_icon, "/notification/home.png"))
            has_icon = blit_png_logo(icon_x, icon_y, icon_size, icon_size, row_icon, true, false);
        else
            has_icon = blit_png_file(icon_x, icon_y, icon_size, icon_size, row_icon);
    }
    int text_x = card ? CARD_X + (has_icon ? CARD_ICON_TEXT : CARD_INSET) : has_icon ? 17 + icon_size : 16;
    int text_w = FB_WIDTH - (card ? 29 : 22) - text_x;
    char fit[REMOTE_HA_GROUP_SIZE + 64];
    if (card) label = fb_fit_text_aa(fit, sizeof(fit), label, ui_device_font(), text_w);
    /* the bridge is away (5.3): its devices and their rows greyed */
    bool greyed = dev >= 0 ? device_away(dev)
                  : dev <= DEVLIST_GROUP_ROW(0) ? user_group_away(DEVLIST_GROUP_ROW(dev)) : remote_ha_away();
    ui_label(text_x, y, text_w, card_h, label, ui_device_font(),
             greyed ? RGB_TEXT_MUTED : RGB_WHITE, false);
    if (chevron) fb_chevron(FB_WIDTH - (card ? 18 : 14), y + card_h / 2, false, is_sel || card ? RGB_TEAL : RGB_TEXT_MUTED);
}

/* Both opening the browser and swiping towards it use this geometry.
 * Drawing the first page doesn't select a device or change browser history. */
void render_device_list(bool preview) {
    int devs[MAX_RF_DEVICES + 1]; /* the first level: also under its Home Assistant row, as a swipe shows it */
    int total = devlist_rows(0, 0, devs, MAX_RF_DEVICES + 1);
    if (total <= 0) {
        ui_empty(tr(STR_NO_DEVICES), tr(STR_CONFIGURE_IN_WEBUI), NULL);
        return;
    }
    list_geom_t g;
    int scroll = list_device_offset(&g, device_list_parent_scroll());
    int pitch = g.row_pitch, card_h = pitch - LIST_ROW_GAP;
    fb_clip_rows(g.y, g.y + g.view_h);
    for (int idx = 0; idx < total; idx++) {
        int y = g.y + idx * pitch - scroll;
        if (y + card_h <= g.y) continue;
        if (y >= g.y + g.view_h) break;
        bool is_sel = ui_key_focus() && idx == g.sel;
        bool pressed = !preview && ui_pressed(BROWSER_X, y, FB_WIDTH - 2 * BROWSER_X, card_h);
        const char *label = tr(STR_HOME_ASSISTANT), *row_icon = devs[idx] < 0 ? ha_home_icon() : NULL;
        char icon[128] = {0};
        if (devs[idx] <= DEVLIST_GROUP_ROW(0)) {
            /* the icon chosen for the group, else its first device's */
            int group = DEVLIST_GROUP_ROW(devs[idx]);
            label = g_rf_dev_groups[group].name;
            if (!resolve_button_icon_id(g_rf_dev_groups[group].icon_id, icon, sizeof(icon)) &&
                !device_icon(user_group_first(group), icon, sizeof(icon))) icon[0] = '\0';
            row_icon = icon;
        }
        device_list_row(devs[idx], label, row_icon, y, card_h, is_sel, pressed, idx + 1 < total, true);
    }
    fb_clip_reset();
    render_scroll_thumb(&g, scroll);
}

/* The Home Assistant groups (level 1), and the devices of the group last opened (2, or 3 for one of the
 * user's), below a heading, row sel selected. preview: drawn behind the page shown (render_device_parent()) at
 * parent_scroll, the page's own scroll left alone. */
static void render_ha_level(int level, int sel, bool preview, int parent_scroll) {
    char title[REMOTE_HA_GROUP_SIZE + 64];
    if (level == 2) ha_group_label(ha_group_first(g_browse_ha_group), title, sizeof(title));
    else if (level == DEVLIST_IN_GROUP && g_browse_ha_group >= 0)
        snprintf(title, sizeof(title), "%s", g_rf_dev_groups[g_browse_ha_group].name);
    else snprintf(title, sizeof(title), "%s", tr(STR_HOME_ASSISTANT));
    ui_back_heading(title, FB_WIDTH);
    int devs[MAX_RF_DEVICES + 1];
    int total = devlist_rows(level, g_browse_ha_group, devs, MAX_RF_DEVICES + 1);
    int first[MAX_RF_DEVICES];
    int groups = level == 1 ? ha_groups(first, MAX_RF_DEVICES) : 0;
    list_geom_t g;
    int scroll;
    if (preview) {
        scroll = list_level_offset(&g, SETTINGS_LIST_Y, total, sel, parent_scroll);
    } else {
        list_geometry(&g);
        scroll = list_scroll_offset();
    }
    int pitch = g.row_pitch, card_h = pitch - LIST_ROW_GAP;
    fb_clip_rows(g.y, g.y + g.view_h);
    for (int idx = scroll > 0 ? scroll / pitch : 0; idx < total; idx++) { /* < 0: pulled past the top */
        int y = g.y + idx * pitch - scroll;
        if (y >= g.y + g.view_h) break;
        bool is_sel = ui_key_focus() && idx == sel;
        bool pressed = !preview && ui_pressed(BROWSER_X, y, FB_WIDTH - 2 * BROWSER_X, card_h);
        char label[REMOTE_HA_GROUP_SIZE + 64] = {0};
        char icon[128] = {0};
        if (level == 1 && idx < groups) {
            ha_group_label(first[idx], label, sizeof(label));
            /* by domain: the group's kind icon, as its devices without one of their own */
            if (!g_ha_group_by_area && !resolve_ha_type_icon(ha_key(first[idx]), icon, sizeof(icon))) icon[0] = '\0';
        } else if (level == 1) {
            /* the switch: what a tap shows next */
            int width = FB_WIDTH - 2 * BROWSER_X;
            ui_cell(BROWSER_X, y, width, card_h, is_sel, pressed);
            ui_label(BROWSER_X + 6, y, width - 12, card_h,
                     tr(g_ha_group_by_area ? STR_HA_BY_DOMAIN : STR_HA_BY_AREA), &g_font_main, RGB_CYAN, true);
            continue;
        }
        device_list_row(devs[idx], label, icon, y, card_h, is_sel, pressed, idx + 1 < total, true);
    }
    fb_clip_reset();
    render_scroll_thumb(&g, scroll);
}

/* A push may take away the group shown, or every Home Assistant device: back to the level that is
 * left. Not during a push, whose tables are empty for a while. */
static int ha_level_left(int level) {
    if (level == 0 || g_is_syncing_config) return level;
    if (level == DEVLIST_IN_GROUP) return user_group_first(g_browse_ha_group) < 0 ? 0 : level;
    if (ha_group_first(0) < 0) return 0;
    return level == 2 && ha_group_first(g_browse_ha_group) < 0 ? 1 : level;
}

/* The group open, by its name: a push may move its place in the list. s_group_at: the place the
 * name was read at, -1: none. */
static char s_group_name[REMOTE_HA_GROUP_SIZE + 64];
static int s_group_at = -1;

/* How many groups a level can open, and one's name, NULL when it has no device: the groups in Home
 * Assistant's list for 2, the user's for DEVLIST_IN_GROUP */
static int list_groups(int level) {
    int first[MAX_RF_DEVICES];
    return level == DEVLIST_IN_GROUP ? g_rf_dev_group_count : ha_groups(first, MAX_RF_DEVICES);
}

static const char *list_group_name(int level, int group) {
    int first = level == DEVLIST_IN_GROUP ? user_group_first(group) : ha_group_first(group);
    return first < 0 ? NULL : level == DEVLIST_IN_GROUP ? g_rf_dev_groups[group].name : ha_key(first);
}

static void list_group_opened(int level) {
    const char *name = list_group_name(level, g_browse_ha_group);
    s_group_at = name ? g_browse_ha_group : -1;
    snprintf(s_group_name, sizeof(s_group_name), "%s", name ? name : "");
}

/* After a push: the place the open group has now, or none (ha_level_left() goes back then) */
static void list_group_follow(void) {
    if (g_browse_ha < 2) {
        s_group_at = -1;
        return;
    }
    if (s_group_at < 0 || s_group_at != g_browse_ha_group) {
        list_group_opened(g_browse_ha);
        return;
    }
    /* still there: two of the user's groups may have one name */
    const char *here = list_group_name(g_browse_ha, g_browse_ha_group);
    if (here && strcmp(here, s_group_name) == 0) return;
    int n = list_groups(g_browse_ha), g = 0;
    for (; g < n; g++) {
        const char *name = list_group_name(g_browse_ha, g);
        if (name && strcmp(name, s_group_name) == 0) break;
    }
    g_browse_ha_group = s_group_at = g < n ? g : -1;
}

static void leave_empty_ha_level(void) {
    /* the group of the device whose page is open is gone: Back goes to the device's own row */
    if (g_browse_dev >= 0 && g_browse_ha == DEVLIST_IN_GROUP && ha_level_left(DEVLIST_IN_GROUP) == 0) {
        g_browse_ha = 0;
        s_parent_scroll = s_top_scroll;
    }
    int left = g_browse_dev < 0 ? ha_level_left(g_browse_ha) : g_browse_ha;
    if (left == g_browse_ha) return;
    g_browse_ha = left;
    g_browse_sel = 0;
}

/* Room for ha_command_label(): the longest label, and the spaces browser_label() adds */
#define HA_LABEL_BUF (REMOTE_HA_LABEL_SIZE + 16)

/* The name of a command on a page with sliders and selects, as it is drawn: a plugin's has its words
 * apart, as on any other device */
static const char *ha_command_label(int dev, const rf_dev_cmd_t *c, char *buf, size_t size) {
    const char *whole = remote_ha_label(dev, c->cmd_idx);
    if (remote_ha_is_plugin(dev)) {
        char name[23];
        remote_command_display_copy(name, sizeof(name), c->name);
        browser_label(whole ? whole : name, buf, size);
        return buf;
    }
    if (whole) return whole;
    remote_command_display_copy(buf, size, c->name);
    return buf;
}

/* Whether a press of the command on its row sends itself, as on a device without a page: a plugin's
 * plain command keeps the icon of its name and its state mark */
static bool is_plain_row(int dev, const rf_dev_cmd_t *c) {
    return !remote_ha_is_device(dev) || (remote_ha_is_plugin(dev) && remote_ha_kind(dev, c->cmd_idx) == RF_HA_KIND_BUTTON);
}

/* A select's options, one a row, the one it shows marked; greyed while the bridge is away */
static void render_ha_options(const rf_dev_cmd_t *c) {
    int dev = g_browse_dev;
    bool away = remote_ha_device_away(dev);
    char name[HA_LABEL_BUF] = {0};
    ui_back_heading(ha_command_label(dev, c, name, sizeof(name)), FB_WIDTH);
    list_geom_t g;
    list_geometry(&g);
    int scroll = list_scroll_offset(), shown = remote_ha_value(dev, c->cmd_idx);
    int pitch = g.row_pitch, card_h = pitch - LIST_ROW_GAP, width = FB_WIDTH - 2 * BROWSER_X;
    fb_clip_rows(g.y, g.y + g.view_h);
    for (int idx = scroll > 0 ? scroll / pitch : 0; idx < g.count; idx++) {
        int y = g.y + idx * pitch - scroll;
        if (y >= g.y + g.view_h) break;
        bool on = idx == shown;
        ui_row(BROWSER_X, y, width, card_h, ui_key_focus() && idx == g_browse_sel,
               ui_pressed(BROWSER_X, y, width, card_h), idx + 1 < g.count);
        uint16_t mark = away || !on ? RGB_TEXT_MUTED : RGB_TEAL;
        int d = HA_OPTION_MARK, mx = BROWSER_X + 10, my = y + (card_h - d) / 2;
        fb_round(mx, my, d, d, d / 2, mark, mark); /* a ring, filled for the option shown */
        fb_round(mx + 2, my + 2, d - 4, d - 4, (d - 4) / 2, RGB_CARD, RGB_CARD);
        if (on) fb_round(mx + 5, my + 5, d - 10, d - 10, (d - 10) / 2, mark, mark);
        bool confirming = device_confirm_pending(idx);
        const char *text = confirming ? tr(STR_CONFIRM_QUESTION) : remote_ha_option(dev, c->cmd_idx, idx);
        int tx = mx + d + 10;
        ui_label(tx, y, BROWSER_X + width - 6 - tx, card_h, text ? text : "", &g_font_main,
                 confirming ? RGB_YELLOW : away ? RGB_TEXT_MUTED : RGB_WHITE, false);
    }
    fb_clip_reset();
    render_scroll_thumb(&g, scroll);
}

static void render_device_page(bool preview);

/* The command the selection was on in the last frame of a device page; row -1 none */
static struct {
    int row;
    char dev_id[sizeof(((rf_device_t *)0)->id)];
    char cmd[sizeof(((rf_dev_cmd_t *)0)->name)];
} s_sel_cmd = { .row = -1 };

/* A push may put a page's commands in another order: the selection stays on its command, or goes
 * to the first row when that is gone. A question asked for the row ends. */
static void page_selection_follow(void) {
    if (g_browse_dev < 0 || browser_options_cmd() >= 0) {
        s_sel_cmd.row = -1;
        return;
    }
    const char *id = g_rf_devices[g_browse_dev].id;
    const rf_dev_cmd_t *c = page_cmd(g_browse_sel);
    if (s_sel_cmd.row == g_browse_sel && strcmp(s_sel_cmd.dev_id, id) == 0 &&
        (!c || strcmp(c->name, s_sel_cmd.cmd) != 0)) {
        int n = page_item_count(), row = 0;
        device_confirm_drop();
        while (row < n && (!(c = page_cmd(row)) || strcmp(c->name, s_sel_cmd.cmd) != 0)) row++;
        g_browse_sel = row < n ? row : 0;
        c = page_cmd(g_browse_sel);
    }
    s_sel_cmd.row = c ? g_browse_sel : -1;
    snprintf(s_sel_cmd.dev_id, sizeof(s_sel_cmd.dev_id), "%s", id);
    snprintf(s_sel_cmd.cmd, sizeof(s_sel_cmd.cmd), "%s", c ? c->name : "");
}

/* The device whose page was open in the last frame, at its place then; -1 none */
static struct {
    int at;
    char id[sizeof(((rf_device_t *)0)->id)];
} s_open_dev = { .at = -1 };

/* A push may give the open device another place, or take it away: its page never turns into another
 * device's, whose commands a tap would send. */
static void open_device_follow(void) {
    int dev = g_browse_dev;
    if (dev >= 0 && s_open_dev.at == dev &&
        (dev >= g_rf_device_count || strcmp(g_rf_devices[dev].id, s_open_dev.id) != 0)) {
        for (dev = g_rf_device_count - 1; dev >= 0 && strcmp(g_rf_devices[dev].id, s_open_dev.id) != 0;) dev--;
        if (dev < 0) {
            device_confirm_drop();
            s_card_view = -1;
            s_opt_cmd = -1;
            g_browse_sel = 0;
        }
        g_browse_dev = dev;
    }
    if (g_browse_dev >= g_rf_device_count) g_browse_dev = -1;
    s_open_dev.at = g_browse_dev;
    if (g_browse_dev >= 0) snprintf(s_open_dev.id, sizeof(s_open_dev.id), "%s", g_rf_devices[g_browse_dev].id);
}

/* A push may take away what is shown: back to what is left of it. From render_screen(), before it
 * compares the page with the last one, so that no page slides over itself. Not during a push. */
void device_browser_settle(void) {
    if (g_current_view != VIEW_DEVICE_BROWSER) {
        s_sel_cmd.row = -1; /* a page opened later starts on its first row */
        s_open_dev.at = -1;
        return;
    }
    if (g_is_syncing_config) return;
    open_device_follow();
    list_group_follow();
    leave_empty_ha_level();
    if (browser_options_cmd() >= 0 && !options_select()) {
        s_opt_cmd = -1;
        g_browse_sel = 0;
    }
    page_selection_follow();
}

/* The page device_browser_back() goes to, as a swipe shows it: the device page a select's options
 * were opened from, the Home Assistant level a device or a group was opened from, else the device
 * list. The page shown keeps its place. */
void render_device_parent(void) {
    if (g_current_view == VIEW_DEVICE_BROWSER && browser_options_cmd() >= 0 && g_browse_dev < g_rf_device_count) {
        render_device_page(true);
        return;
    }
    int dev = g_browse_dev;
    int level = g_current_view != VIEW_DEVICE_BROWSER ? 0 : dev >= 0 ? g_browse_ha
                : g_browse_ha == DEVLIST_IN_GROUP ? 0 : g_browse_ha - 1;
    int left = level > 0 ? ha_level_left(level) : 0;
    if (left <= 0) {
        render_device_list(true);
        return;
    }
    int sel = left != level ? 0 : dev >= 0 ? devlist_row_of(level, dev) : g_browse_ha_group;
    render_ha_level(left, sel, true, dev >= 0 ? s_parent_scroll : -1);
}

void render_device_browser_view(void) {
    device_browser_settle();
    if (g_browse_dev >= g_rf_device_count) g_browse_dev = -1;
    if (g_browse_dev < 0 && g_browse_ha > 0) {
        render_ha_level(g_browse_ha, g_browse_sel, false, 0);
        return;
    }
    if (g_browse_dev < 0) {
        render_device_list(false);
        return;
    }
    if (browser_options_cmd() >= 0) {
        const rf_dev_cmd_t *c = options_select();
        if (c) {
            render_ha_options(c);
            return;
        }
    }
    render_device_page(false);
}

/* A command's name at the start of its row and its icon (a path, or NULL) at the end, so that the
 * names line up with and without an icon; or the icon alone, in the middle */
static void command_row(int y, int width, int card_h, const char *label, uint16_t col, const char *icon, bool icon_only) {
    int icon_size = ui_row_icon_size(20, card_h, width), iy = y + (card_h - icon_size) / 2;
    if (icon && icon_only && blit_png_file(BROWSER_X + (width - icon_size) / 2, iy, icon_size, icon_size, icon)) return;
    bool rtl = label_is_rtl(label);
    const int inset = card_menus() ? CARD_INSET : 6;
    int x = BROWSER_X + inset, room = width - 2 * inset;
    /* An icon must never displace a command name. */
    int left = room - 6 - fb_text_width_aa(label, &g_font_main);
    if (icon && left >= 20) {
        icon_size = ui_row_icon_size(20, card_h, left);
        iy = y + (card_h - icon_size) / 2;
        if (blit_png_file(rtl ? x : x + room - icon_size, iy, icon_size, icon_size, icon)) {
            room -= icon_size + 6;
            if (rtl) x += icon_size + 6;
        }
    }
    char fit[HA_LABEL_BUF + REMOTE_HA_OPTION_SIZE + 5];
    if (card_menus()) label = fb_fit_text_aa(fit, sizeof(fit), label, &g_font_main, room);
    ui_label_side(x, y, room, card_h, label, &g_font_main, col, rtl);
}

/* What stands before a value the device never confirmed (docs/HARMONY_RF_PROTOCOL.md 5.3) */
static const char *assumed_mark(int dev) {
    return remote_ha_assumed(dev) ? "~" : "";
}

static int slider_percent(int value) {
    return (value * 100 + RF_HA_SLIDER_SCALE / 2) / RF_HA_SLIDER_SCALE;
}

/* A round-cornered button of a thermostat's target with a "-" or a "+"; way: -1 or 1 */
static void ha_temp_draw_button(int x, int y, int way, bool on, bool pressed) {
    int w = HA_TEMP_BTN_W, h = HA_TEMP_BTN_H, arm = 18, bar = 3;
    uint16_t edge = pressed ? RGB_TEAL : fb_mix(RGB_BG, RGB_TEXT_MUTED, on ? 14 : 8);
    uint16_t col = on ? RGB_WHITE : RGB_TEXT_MUTED;
    fb_round(x, y, w, h, 12, edge, edge);
    if (!pressed) fb_round(x + 2, y + 2, w - 4, h - 4, 10, RGB_CARD, RGB_CARD);
    fb_fill_rect(x + (w - arm) / 2, y + (h - bar) / 2, arm, bar, col);
    if (way > 0) fb_fill_rect(x + (w - bar) / 2, y + (h - arm) / 2, bar, arm, col);
}

/* A thermostat's target in a card row_h high: its name (or "Confirm?") over the "-" button, the
 * target with the room's temperature under it, and the "+" button */
static void ha_temp_card(int y, int row_h, const char *title, uint16_t col, const rf_dev_cmd_t *c, int value,
                         const remote_ha_range_t *range, bool asking, bool preview) {
    int dev = g_browse_dev, by = y + row_h - HA_TEMP_BTN_H - 8;
    int mx = HA_TEMP_SIDE, mw = FB_WIDTH - 2 * HA_TEMP_SIDE;
    ui_label(BROWSER_X + 6, y + 2, FB_WIDTH - 2 * BROWSER_X - 12, by - y - 4, title, &g_font_main, col, true);
    bool live = !remote_ha_device_away(dev) && remote_ha_sendable(dev, c->cmd_idx) && value >= 0;
    for (int way = -1; way <= 1; way += 2) {
        int x = way < 0 ? HA_TEMP_SIDE - 4 - HA_TEMP_BTN_W : FB_WIDTH - HA_TEMP_SIDE + 4;
        bool on = live && remote_ha_range_step(range, value, way) != value;
        ha_temp_draw_button(x, by, way, on,
                            on && !preview && ui_pressed(way < 0 ? BROWSER_X : FB_WIDTH - HA_TEMP_SIDE, y,
                                                         HA_TEMP_SIDE - BROWSER_X, row_h));
    }
    char text[REMOTE_HA_UNIT_SIZE + 18] = "--", now[16];
    if (value >= 0) {
        char target[REMOTE_HA_UNIT_SIZE + 16];
        remote_ha_range_text(range, value, target, sizeof(target));
        snprintf(text, sizeof(text), "%s%s", assumed_mark(dev), target);
    }
    bool has_room = remote_ha_room_text(dev, now, sizeof(now));
    int th = has_room ? HA_TEMP_BTN_H * 3 / 5 : HA_TEMP_BTN_H;
    ui_label(mx, by, mw, th, text, ui_device_font(), asking ? RGB_YELLOW : live ? RGB_WHITE : RGB_TEXT_MUTED, true);
    if (!has_room) return;
    /* two texts, not one: a right-to-left name would turn the unit round. No name where both do not fit. */
    const font_aa_t *small = g_theme.font_main_base ? g_theme.font_main_base : &g_font_main;
    const char *name = tr(STR_HA_ROOM);
    int nw = fb_text_width_aa(name, small) + 4, tw = fb_text_width_aa(now, small);
    if (nw + tw > mw + 6) nw = 0;
    int x = mx + (mw - nw - tw) / 2, ry = by + th + (HA_TEMP_BTN_H - th - small->height) / 2;
    bool rtl = remote_lang_is_rtl();
    if (nw) fb_draw_text_aa(rtl ? x + tw + 4 : x, ry, name, RGB_TEXT_MUTED, small);
    if (tw <= mw) fb_draw_text_aa(rtl ? x : x + nw, ry, now, RGB_TEXT_MUTED, small);
}

/* The browsed device's commands. preview: drawn behind the options of one of its selects, which
 * are the page shown and keep their own scroll. */
static void render_device_page(bool preview) {
    ui_back_heading(g_rf_devices[g_browse_dev].name, FB_WIDTH);
    if (receiver_row_is(g_rf_devices[g_browse_dev].id)) draw_receiver_panel(SETTINGS_LIST_Y, receiver_page_h() - 6);
    int total = page_item_count();
    if (!total) {
        ui_label(14, browser_list_y() + 10, FB_WIDTH - 28, 46, tr(STR_CONFIGURE_IN_WEBUI),
                 &g_font_main, RGB_TEXT_MUTED, false);
        return;
    }
    list_geom_t g;
    int scroll, sel = preview ? options_page_row() : g_browse_sel;
    if (preview) {
        scroll = list_level_offset(&g, page_list_y(), total, sel, s_page_scroll);
    } else {
        list_geometry(&g);
        scroll = list_scroll_offset();
    }
    int pitch = g.row_pitch, card_h = pitch - LIST_ROW_GAP;
    int width = FB_WIDTH - 2 * BROWSER_X;
    fb_clip_rows(g.y, g.y + g.view_h);
    /* one row earlier: a tall slider card above the first visible row still shows its lower half */
    for (int idx = scroll / pitch > 0 ? scroll / pitch - 1 : 0; idx < total; idx++) {
        int y = g.y + idx * pitch - scroll;
        if (y >= g.y + g.view_h) break;
        bool is_sel = ui_key_focus() && idx == sel;
        unsigned hold_pulse = 0;
        bool is_held = !preview && screen_btn_is_held(0, idx, true, &hold_pulse);
        bool pressed = is_held || (!preview && ui_pressed(BROWSER_X, y, width, card_h));
        const rf_dev_cmd_t *c = page_cmd(idx);
        bool confirming = !preview && c && (c->flags & RF_BTN_FLAG_CONFIRM) && device_confirm_pending(idx);
        if (!c && remote_ha_is_device(g_browse_dev)) continue; /* the slider above covers it */
        /* a slider takes the row after it too: one tall card, the label over the track, which is far
         * from the heading above and the command below */
        int row_h = card_h + (page_row_span(idx) - 1) * pitch;
        if (row_h != card_h) pressed = is_held || (!preview && ui_pressed(BROWSER_X, y, width, row_h));
        char command_label[HA_LABEL_BUF] = {0};
        char label[HA_LABEL_BUF] = {0};
        const bool plain = !c || is_plain_row(g_browse_dev, c);
        if (confirming) {
            snprintf(label, sizeof(label), "%s", tr(STR_CONFIRM_QUESTION));
        } else if (c) {
            char name[23] = {0};
            const char *whole = remote_ha_label(g_browse_dev, c->cmd_idx); /* only a page has long ones */
            remote_command_display_copy(name, sizeof(name), c->name);
            browser_label(whole ? whole : name, label, sizeof(label));
        }
        uint16_t text_col = confirming ? RGB_YELLOW : RGB_WHITE;
        char dev_icon_path[128] = {0};
        remote_ha_range_t range;
        bool temp = c && remote_ha_range(g_browse_dev, c->cmd_idx, &range);
        if (temp) pressed = false; /* its buttons show it */
        ui_cell(BROWSER_X, y, width, row_h, is_sel || is_held || confirming, pressed);
        if (is_held) ui_draw_hold_feedback(BROWSER_X, y, width, row_h, hold_pulse);
        if (!plain) {
            /* A Home Assistant command, or a plugin's slider or select.
             * Home Assistant's: its label as Home Assistant gives it, with the state its
             * field has: a select its option, a button or a switch on or off, a slider its track;
             * greyed while the bridge is away or when a press sends nothing; a button or a switch
             * with an icon chosen for it shows that too (docs/HARMONY_RF_PROTOCOL.md 5.3) */
            int dev = g_browse_dev;
            bool away = remote_ha_device_away(dev);
            char text[HA_LABEL_BUF + REMOTE_HA_OPTION_SIZE + 5];
            snprintf(text, sizeof(text), "%s", ha_command_label(dev, c, command_label, sizeof(command_label)));
            uint8_t kind = remote_ha_kind(dev, c->cmd_idx);
            int value = kind == RF_HA_KIND_SLIDER && !preview ? ha_slider_shown(idx, c) : remote_ha_value(dev, c->cmd_idx);
            if (kind == RF_HA_KIND_SLIDER && s_ha_drag.active && !s_ha_drag.dead && s_ha_drag.idx == idx && ha_drag_same())
                value = (int)ha_drag_value(s_ha_drag.x); /* follows the finger */
            const char *opt = kind == RF_HA_KIND_SELECT && value >= 0 ? remote_ha_option(dev, c->cmd_idx, value) : NULL;
            int flag = remote_ha_flag(dev, c->cmd_idx);
            if (flag >= 0) opt = tr(flag ? STR_THEME_ON : STR_THEME_OFF);
            char in_unit[REMOTE_HA_UNIT_SIZE + 16];
            uint8_t field = remote_ha_field(dev, c->cmd_idx);
            int kelvin = field == RF_HA_FIELD_COLOR_TEMP ? remote_ha_kelvin(dev, value) : -1;
            if (kind == RF_HA_KIND_SLIDER && !temp && value >= 0) {
                /* beside the name: left of the track there is no room for a unit, "~100%" or "~2700 K" */
                if (remote_ha_unit_text(dev, c->cmd_idx, value, in_unit, sizeof(in_unit))) {
                    opt = in_unit;
                } else if (remote_ha_assumed(dev) && field != RF_HA_FIELD_HUE) {
                    if (kelvin > 0) snprintf(in_unit, sizeof(in_unit), "%d K", kelvin);
                    else snprintf(in_unit, sizeof(in_unit), "%d%%", slider_percent(value));
                    opt = in_unit;
                }
            }
            if (opt && opt[0]) {
                size_t l = strlen(text);
                snprintf(text + l, sizeof(text) - l, ": %s%s", assumed_mark(dev), opt);
            }
            if (confirming) snprintf(text, sizeof(text), "%s", tr(STR_CONFIRM_QUESTION));
            uint16_t col = confirming ? RGB_YELLOW
                         : away || !remote_ha_sendable(dev, c->cmd_idx) ? RGB_TEXT_MUTED : RGB_WHITE;
            if (temp) {
                ha_temp_card(y, row_h, text, col, c, value, &range, confirming, preview);
            } else if (kind == RF_HA_KIND_SLIDER) {
                /* A track as thick as a finger's aim allows, a knob where the value is and the
                 * value in percent left of the track, over the edge that is the page's; the whole
                 * row takes the touch. A light's white has its kelvin there, or its name while the
                 * light shows a colour, and its colour "RGB" */
                bool band = field == RF_HA_FIELD_COLOR_TEMP || field == RF_HA_FIELD_HUE;
                /* a light's white and colour: named beside the track, but for an assumed white */
                bool titled = confirming || !band || opt == in_unit;
                int th = HA_TRACK_H, ty = y + (titled ? row_h * 3 / 5 : row_h / 2) - th / 2;
                char side[REMOTE_HA_LABEL_SIZE] = {0};
                if (field == RF_HA_FIELD_HUE) snprintf(side, sizeof(side), "%sRGB", value >= 0 && !confirming ? assumed_mark(dev) : "");
                else if (kelvin > 0 && (confirming || opt != in_unit)) snprintf(side, sizeof(side), "%d K", kelvin);
                else if (!titled)
                    snprintf(side, sizeof(side), "%s", ha_command_label(dev, c, command_label, sizeof(command_label)));
                else if (value >= 0 && !band && opt != in_unit)
                    snprintf(side, sizeof(side), "%d%%", slider_percent(value));
                ui_label(2, ty - 6, HA_TRACK_X - HA_KNOB / 2 - 2, th + 12, side, &g_font_main, col, true);
                if (titled) ui_label(BROWSER_X + 6, y + 1, width - 12, ty - y - 6, text, &g_font_main, col, true);
                int tx = HA_TRACK_X, tw = HA_TRACK_W;
                uint16_t on = away ? RGB_TEXT_MUTED : RGB_TEAL;
                band = band && !away;
                if (band) ha_draw_band(field, tx, ty, tw, th);
                else fb_round(tx, ty, tw, th, th / 2, fb_mix(RGB_BG, RGB_TEXT_MUTED, 14), fb_mix(RGB_BG, RGB_TEXT_MUTED, 10));
                if (value >= 0) {
                    int fill = tw * value / RF_HA_SLIDER_SCALE;
                    if (fill >= th && !band) fb_round(tx, ty, fill, th, th / 2, on, on);
                    int k = HA_KNOB, kx = tx + fill - k / 2, ky = ty + th / 2 - k / 2;
                    fb_round(kx, ky, k, k, k / 2, away ? RGB_TEXT_MUTED : RGB_WHITE,
                             away ? RGB_TEXT_MUTED : fb_mix(RGB_WHITE, RGB_TEAL, 6));
                    if (band) { /* the colour chosen, inside the knob */
                        uint16_t chosen = ha_band_color(field, value);
                        fb_round(kx + 5, ky + 5, k - 10, k - 10, k / 2 - 5, chosen, chosen);
                    }
                }
            } else if (kind == RF_HA_KIND_SELECT) {
                /* it opens the list of its options */
                const int inset = card_menus() ? CARD_INSET : 6;
                char fit[sizeof(text)];
                ui_label_side(BROWSER_X + inset, y, width - 20 - inset, card_h,
                              card_menus() ? fb_fit_text_aa(fit, sizeof(fit), text, &g_font_main, width - 20 - inset) : text,
                              &g_font_main, col, false);
                fb_chevron(BROWSER_X + width - 12, y + card_h / 2, false, is_sel ? RGB_TEAL : RGB_TEXT_MUTED);
            } else {
                bool icon = !confirming && !away &&
                            resolve_button_icon_id(c->icon_id, dev_icon_path, sizeof(dev_icon_path));
                command_row(y, width, card_h, text, col, icon ? dev_icon_path : NULL,
                            (c->flags & RF_BTN_FLAG_ICON_ONLY) != 0);
            }
            continue;
        }
        bool has_icon = !confirming && c && (resolve_button_icon_id(c->icon_id, dev_icon_path, sizeof(dev_icon_path)) ||
                              resolve_button_icon(NULL, c->name, dev_icon_path, sizeof(dev_icon_path)));
        bool icon_only = has_icon && (c->flags & RF_BTN_FLAG_ICON_ONLY) != 0;
        /* the label is centred in what the state mark leaves of the row; none while it asks to confirm */
        int mark_w = c && !confirming ? ui_draw_state_mark(BROWSER_X, y, width, card_h, c->ui_state, c->ui_level, !icon_only) : 0;
        command_row(y, icon_only ? width : width - mark_w, card_h, label, text_col, has_icon ? dev_icon_path : NULL, icon_only);
    }
    fb_clip_reset();
    render_scroll_thumb(&g, scroll);
}

/* The same small edge mark for live content and a neighbouring page. */
void render_scroll_thumb(const list_geom_t *g, int scroll) {
    if (g->total_h <= g->view_h || g->view_h <= 0) return;
    int track = g->view_h;
    int max = g->total_h - g->view_h;
    int thumb = track * g->view_h / g->total_h;
    if (thumb < 16) thumb = 16;
    if (thumb > 46) thumb = 46;
    if (thumb > track) thumb = track;
    if (scroll < 0) scroll = 0;
    if (scroll > max) scroll = max;
    fb_fill_rect(FB_WIDTH - 3, g->y + (track - thumb) * scroll / max, 2, thumb,
                 ui_scroll_active() ? RGB_TEAL : fb_mix(RGB_BG, RGB_TEXT_MUTED, 23));
}
