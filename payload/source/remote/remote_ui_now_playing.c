/*
 * Remote Now Playing UI (docs/NOW_PLAYING_DESIGN.md section 8):
 *   - Hero card on the activity screen (when no screen buttons or in Carousel layout)
 *   - Docked bar (46 px above gesture handle) on the activity buttons / numpad pages
 *   - Full Now Playing screen overlay:
 *       * cover PNG (up to 120x120 from /tmp/media_covers/<hash>.png) or device icon fallback
 *       * title, artist, app, elapsed/duration, progress bar (draggable SeekTo on lift)
 *       * Previous, PlayPause (or Play & Pause), Next, Shuffle, Repeat (only when advertised)
 *       * volume strip sending hard keys VolumeDown / VolumeMute / VolumeUp
 *       * opened by tapping the card/dock, or by a key/button with RF_ATYPE_NOW_PLAYING
 */

#include "remote_ui.h"
#include "remote_config.h"
#include "remote_fb.h"
#include "remote_rf.h"
#include "remote_input.h"
#include "remote_picture.h"
#include "media_control.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

static pthread_mutex_t s_np_ui_lock = PTHREAD_MUTEX_INITIALIZER;
static bool s_np_open = false;
static bool s_np_dragging = false;
static uint32_t s_np_drag_sec = 0;

/* Full-screen geometry (240x320 LCD, content starts at UI_CONTENT_Y=38). */
#define NP_HDR_Y      UI_CONTENT_Y
#define NP_HDR_H      28
#define NP_BACK_X     6
#define NP_BACK_W     34
#define NP_COVER_SZ   96
#define NP_COVER_X    ((FB_WIDTH - NP_COVER_SZ) / 2)
#define NP_COVER_Y    (NP_HDR_Y + NP_HDR_H + 4)
#define NP_TEXT_Y     (NP_COVER_Y + NP_COVER_SZ + 5)
#define NP_PROG_X     18
#define NP_PROG_W     (FB_WIDTH - 36)
#define NP_PROG_Y     (NP_TEXT_Y + 40)
#define NP_PROG_H     6
#define NP_CTL_Y      (NP_PROG_Y + 30)
#define NP_CTL_H      34
#define NP_VOL_Y      (FB_HEIGHT - 36)
#define NP_VOL_H      28

bool np_has_session(void) {
    return g_now_playing.state == RF_NP_PLAYING || g_now_playing.state == RF_NP_PAUSED;
}

bool np_view_visible(void) {
    return g_screen_on &&
           (s_np_open || g_current_view == VIEW_DEVICES || g_current_view == VIEW_NUMPAD ||
            (g_current_view == VIEW_ACTIVITIES && home_layout_is_carousel()));
}

int np_matching_dev_idx(const rf_activity_t *act) {
    if (!g_now_playing.device_id[0]) return -1;
    if (act) {
        for (int i = 0; i < act->dev_count && i < MAX_RF_DEVICES; i++) {
            uint8_t di = act->devs[i];
            if (di < g_rf_device_count &&
                strncmp(g_rf_devices[di].id, g_now_playing.device_id, RF_NP_ID_LEN) == 0) {
                return (int)di;
            }
        }
    }
    for (int i = 0; i < g_rf_device_count; i++) {
        if (strncmp(g_rf_devices[i].id, g_now_playing.device_id, RF_NP_ID_LEN) == 0) return i;
    }
    return -1;
}

uint32_t np_current_elapsed_s(void) {
    if (!(g_now_playing.flags & RF_NP_F_ELAPSED)) return 0;
    uint32_t el = g_now_playing.elapsed_s;
    if (g_now_playing.state == RF_NP_PLAYING && g_now_playing.updated_ms > 0) {
        uint64_t now = get_monotonic_ms();
        if (now > g_now_playing.updated_ms) el += (uint32_t)((now - g_now_playing.updated_ms) / 1000ULL);
    }
    if ((g_now_playing.flags & RF_NP_F_DURATION) && g_now_playing.duration_s > 0 &&
        el > g_now_playing.duration_s) {
        el = g_now_playing.duration_s;
    }
    return el;
}

void np_format_time(uint32_t sec, char *out, size_t sz) {
    if (!out || sz == 0) return;
    uint32_t h = sec / 3600u;
    uint32_t m = (sec % 3600u) / 60u;
    uint32_t s = sec % 60u;
    if (h > 0) snprintf(out, sz, "%u:%02u:%02u", h, m, s);
    else snprintf(out, sz, "%u:%02u", m, s);
}

void np_draw_mini_status(int x, int cy, uint16_t col, uint8_t state) {
    if (state == RF_NP_PLAYING) {
        static const int k_h[3] = { 4, 9, 6 };
        for (int i = 0; i < 3; i++)
            fb_fill_rect(x + i * 3, cy - k_h[i] / 2, 2, k_h[i], col);
    } else if (state == RF_NP_PAUSED) {
        fb_fill_rect(x + 1, cy - 4, 2, 8, col);
        fb_fill_rect(x + 5, cy - 4, 2, 8, col);
    } else {
        fb_fill_rect(x, cy - 1, 2, 2, col);
        fb_fill_rect(x + 3, cy - 1, 2, 2, col);
        fb_fill_rect(x + 6, cy - 1, 2, 2, col);
    }
}

static uint16_t np_accent(void) {
    return (g_now_playing.state == RF_NP_PLAYING) ? RGB_TEAL :
           (g_now_playing.state == RF_NP_PAUSED)  ? RGB_YELLOW : RGB_TEXT_MUTED;
}

static bool np_cover_path(char *out, size_t out_sz) {
    if (!out || out_sz == 0) return false;
    out[0] = '\0';
    if (!(g_now_playing.flags & RF_NP_F_COVER) || strlen(g_now_playing.cover_hex) != 16) return false;
    snprintf(out, out_sz, "%s/%s.png", RF_MEDIA_COVER_CACHE_DIR, g_now_playing.cover_hex);
    char fs[256];
    struct stat st;
    return stat(remote_fs_path(out, fs, sizeof(fs)), &st) == 0 && st.st_size > 0;
}

static bool np_draw_source_icon(const rf_activity_t *act, int dev_idx, int x, int y, int sz) {
    char icon[128] = {0};
    if (dev_idx >= 0 && dev_idx < g_rf_device_count) {
        const rf_device_t *nd = &g_rf_devices[dev_idx];
        if (resolve_device_icon(nd->icon_id, nd->icon, nd->name, nd->id, icon, sizeof(icon)) &&
            blit_png_file(x, y, sz, sz, icon)) {
            return true;
        }
    }
    if (act) {
        resolve_activity_icon_for_id(act->id, act->icon_id, act->icon, act->name, icon, sizeof(icon));
        if (icon[0] && fb_activity_icon(x, y, sz, icon, true)) return true;
    }
    return false;
}

static const char *np_display_title(const rf_activity_t *act, int dev_idx) {
    if (g_now_playing.title[0]) return g_now_playing.title;
    if (g_now_playing.app[0]) return g_now_playing.app;
    if (dev_idx >= 0 && dev_idx < g_rf_device_count) return g_rf_devices[dev_idx].name;
    if (act) return act->name;
    return "";
}

static const char *np_display_subtitle(const rf_activity_t *act, int dev_idx) {
    const char *title = np_display_title(act, dev_idx);
    if (g_now_playing.artist[0]) return g_now_playing.artist;
    if (g_now_playing.app[0] && strcasecmp(g_now_playing.app, title) != 0) return g_now_playing.app;
    return "";
}

static void np_draw_mute_badge(int x, int cy, uint16_t col) {
    /* Small crossed speaker mark indicating muted state. */
    fb_fill_rect(x, cy - 2, 2, 4, col);
    fb_fill_rect(x + 2, cy - 3, 2, 6, col);
    fb_fill_rect(x + 5, cy - 2, 1, 1, col);
    fb_fill_rect(x + 6, cy - 1, 1, 2, col);
    fb_fill_rect(x + 7, cy, 1, 1, col);
    fb_fill_rect(x + 7, cy - 2, 1, 1, col);
    fb_fill_rect(x + 5, cy + 1, 1, 1, col);
}

static void np_panel(int x, int y, int w, int h, bool pressed) {
    fb_round(x, y, w, h, 10, RGB_CARD_BORDER, RGB_CARD_BORDER);
    uint16_t fill = pressed ? RGB_CARD_SEL : RGB_CARD;
    fb_round(x + 1, y + 1, w - 2, h - 2, 9, fill, fill);
}

/* ---- Activity screen Hero card ---- */

void np_draw_hero_card(const rf_activity_t *act, int x, int card_y, int card_bot, int np_dev_idx) {
    bool is_light = (g_theme.pal.bg > 0x7FFF);
    uint16_t accent = np_accent();
    uint16_t track_col = is_light ? fb_mix(RGB_BG, RGB_TEXT_MUTED, 8) : fb_mix(RGB_BG, RGB_WHITE, 6);
    const font_aa_t *f = g_theme.font_main_base ? g_theme.font_main_base : &g_font_main;
    const font_aa_t *ft = g_theme.font_title ? g_theme.font_title : f;

    int cx = x + 6, cw = FB_WIDTH - 12;
    card_y += 4;
    int ch = card_bot - card_y - 2;
    if (ch < 56) return;
    np_panel(cx, card_y, cw, ch, false);

    int ix = cx + 10, iw = cw - 20;
    int pad = ch < 100 ? 6 : 9;
    int row_y = card_y + pad;
    int row_h = f->height > 16 ? f->height : 16;

    /* Status mark + optional Paused label + mute mark */
    const char *word = g_now_playing.state == RF_NP_PAUSED ? tr(STR_PAUSED) : "";
    int word_w = word[0] ? fb_text_width_aa(word, f) + 5 : 0;
    int mute_w = (g_now_playing.flags & RF_NP_F_MUTED) ? 12 : 0;
    int mark_x = ix + iw - 8 - word_w;
    if (mute_w) {
        np_draw_mute_badge(mark_x - mute_w, row_y + row_h / 2, RGB_RED);
    }
    np_draw_mini_status(mark_x, row_y + row_h / 2, accent, g_now_playing.state);
    if (word[0]) fb_draw_text_aa(mark_x + 11, row_y + (row_h - f->height) / 2, word, accent, f);

    int tx = ix;
    if (np_draw_source_icon(act, np_dev_idx, ix, row_y, row_h)) tx += row_h + 6;
    const char *title = np_display_title(act, np_dev_idx);
    const char *app = g_now_playing.app;
    bool app_eq_title = app[0] && strcasecmp(title, app) == 0;
    const char *src = (!app_eq_title && app[0]) ? app :
                      (np_dev_idx >= 0 && np_dev_idx < g_rf_device_count) ? g_rf_devices[np_dev_idx].name :
                      act ? act->name : "";
    int src_room = mark_x - mute_w - tx - 6;
    if (src[0] && src_room > 20) {
        char sfit[48];
        fb_fit_text_aa(sfit, sizeof(sfit), src, f, src_room);
        fb_draw_text_aa(tx, row_y + (row_h - f->height) / 2, sfit, RGB_TEXT_MUTED, f);
    }

    /* Optional cover thumbnail on the left when tall enough */
    char cov[128];
    int cov_sz = 0;
    int text_x = ix, text_w = iw;
    int body_y = row_y + row_h + (ch < 100 ? 4 : 8);
    if (ch >= 100 && np_cover_path(cov, sizeof(cov))) {
        cov_sz = ch >= 132 ? 56 : 44;
        np_panel(ix - 1, body_y - 1, cov_sz + 2, cov_sz + 2, false);
        if (blit_png_file(ix, body_y, cov_sz, cov_sz, cov)) {
            text_x = ix + cov_sz + 10;
            text_w = iw - cov_sz - 10;
        } else {
            cov_sz = 0;
        }
    }

    char tfit[64];
    fb_fit_text_aa(tfit, sizeof(tfit), title, ft, text_w);
    fb_draw_text_aa(text_x, body_y, tfit, RGB_WHITE, ft);

    const char *sub = np_display_subtitle(act, np_dev_idx);
    if (sub[0] && body_y + ft->height + f->height + 2 <= card_y + ch - 20) {
        char afit[64];
        fb_fit_text_aa(afit, sizeof(afit), sub, f, text_w);
        fb_draw_text_aa(text_x, body_y + ft->height + 2, afit, RGB_TEXT_MUTED, f);
    }

    /* Progress bar when elapsed or duration is known (never invent a "Live" badge) */
    bool has_el = (g_now_playing.flags & RF_NP_F_ELAPSED) != 0;
    bool has_dur = (g_now_playing.flags & RF_NP_F_DURATION) != 0 && g_now_playing.duration_s > 0;
    if (has_el || has_dur) {
        uint32_t el = has_el ? np_current_elapsed_s() : 0;
        int py = card_y + ch - 12;
        int bw = iw;
        if (has_el) {
            char eb[16], db[16];
            np_format_time(el, eb, sizeof(eb));
            int ew = fb_text_width_aa(eb, f);
            fb_draw_text_aa(ix, py - f->height - 2, eb, RGB_TEXT_MUTED, f);
            (void)ew;
            if (has_dur) {
                np_format_time(g_now_playing.duration_s, db, sizeof(db));
                int dw = fb_text_width_aa(db, f);
                fb_draw_text_aa(ix + iw - dw, py - f->height - 2, db, RGB_TEXT_MUTED, f);
            }
        }
        fb_round(ix, py, bw, 4, 2, track_col, track_col);
        if (has_dur) {
            int fw = (int)((uint64_t)bw * (el > g_now_playing.duration_s ? g_now_playing.duration_s : el) / g_now_playing.duration_s);
            if (fw > 0) fb_round(ix, py, fw < 4 ? 4 : fw, 4, 2, accent, accent);
        }
    }
}

/* ---- Docked Bar (46 px above gesture handle) ---- */

void np_draw_dock_bar(int x, int y, int w, int h, bool has_receiver) {
    (void)has_receiver;
    if (h < 24 || !np_has_session()) return;
    bool is_light = (g_theme.pal.bg > 0x7FFF);
    uint16_t accent = np_accent();
    uint16_t track_col = is_light ? fb_mix(RGB_BG, RGB_TEXT_MUTED, 8) : fb_mix(RGB_BG, RGB_WHITE, 6);
    const font_aa_t *f = g_theme.font_main_base ? g_theme.font_main_base : &g_font_main;

    np_panel(x, y, w, h, ui_pressed(x, y, w, h));
    int ix = x + 9, iw = w - 18;
    int cy = y + (h - 5) / 2;

    np_draw_mini_status(ix, cy, accent, g_now_playing.state);
    int tx = ix + 13;
    int right = ix + iw;
    if (g_now_playing.flags & RF_NP_F_MUTED) {
        right -= 12;
        np_draw_mute_badge(right + 2, cy, RGB_RED);
    }

    int tw = right - tx;
    const char *title = np_display_title(NULL, np_matching_dev_idx(NULL));
    const char *sub = np_display_subtitle(NULL, np_matching_dev_idx(NULL));
    char line[64];
    if (sub[0] && h >= 36) {
        fb_fit_text_aa(line, sizeof(line), title, f, tw);
        fb_draw_text_aa(tx, y + 4, line, RGB_WHITE, f);
        fb_fit_text_aa(line, sizeof(line), sub, f, tw);
        fb_draw_text_aa(tx, y + 4 + f->height, line, RGB_TEXT_MUTED, f);
    } else {
        fb_fit_text_aa(line, sizeof(line), title, f, tw);
        fb_draw_text_aa(tx, cy - f->height / 2, line, RGB_WHITE, f);
    }

    bool has_el = (g_now_playing.flags & RF_NP_F_ELAPSED) != 0;
    bool has_dur = (g_now_playing.flags & RF_NP_F_DURATION) != 0 && g_now_playing.duration_s > 0;
    if (has_el && has_dur) {
        uint32_t el = np_current_elapsed_s();
        int py = y + h - 5;
        fb_round(x + 6, py, w - 12, 3, 1, track_col, track_col);
        int fw = (int)((uint64_t)(w - 12) * (el > g_now_playing.duration_s ? g_now_playing.duration_s : el) / g_now_playing.duration_s);
        if (fw > 0) fb_round(x + 6, py, fw < 3 ? 3 : fw, 3, 1, accent, accent);
    }
}

/* ---- Full Now Playing screen overlay ---- */

typedef struct {
    int x, y, w, h;
    uint8_t control;
    bool is_key;
    uint16_t key_code;
} np_btn_t;

static int np_build_transport_btns(np_btn_t out[6]) {
    uint16_t c = g_now_playing.controls;
    uint8_t list[6];
    int n = 0;
    if (c & MC_BIT(MC_SHUFFLE)) list[n++] = MC_SHUFFLE;
    if (c & MC_BIT(MC_PREVIOUS)) list[n++] = MC_PREVIOUS;
    if (c & MC_BIT(MC_PLAY_PAUSE)) list[n++] = MC_PLAY_PAUSE;
    else {
        if (c & MC_BIT(MC_PLAY)) list[n++] = MC_PLAY;
        if (c & MC_BIT(MC_PAUSE)) list[n++] = MC_PAUSE;
    }
    if (c & MC_BIT(MC_NEXT)) list[n++] = MC_NEXT;
    if (c & MC_BIT(MC_REPEAT)) list[n++] = MC_REPEAT;
    if (n == 0) return 0;

    int gap = 6;
    int avail = FB_WIDTH - 16;
    int bw = (avail - (n - 1) * gap) / n;
    if (bw > 44) bw = 44;
    int total_w = n * bw + (n - 1) * gap;
    int sx = (FB_WIDTH - total_w) / 2;
    for (int i = 0; i < n; i++) {
        out[i] = (np_btn_t){ sx + i * (bw + gap), NP_CTL_Y, bw, NP_CTL_H, list[i], false, 0 };
    }
    return n;
}

static void np_build_vol_btns(np_btn_t out[3]) {
    int gap = 8;
    int bw = (FB_WIDTH - 24 - 2 * gap) / 3;
    out[0] = (np_btn_t){ 12, NP_VOL_Y, bw, NP_VOL_H, MC_VOLUME_DOWN, true, 0x00EA };
    out[1] = (np_btn_t){ 12 + bw + gap, NP_VOL_Y, bw, NP_VOL_H, MC_MUTE, true, 0x00E2 };
    out[2] = (np_btn_t){ 12 + 2 * (bw + gap), NP_VOL_Y, bw, NP_VOL_H, MC_VOLUME_UP, true, 0x00E9 };
}

static void np_draw_btn_glyph(const np_btn_t *b, uint16_t col) {
    int cx = b->x + b->w / 2;
    int cy = b->y + b->h / 2;
    const font_aa_t *f = g_theme.font_main_base ? g_theme.font_main_base : &g_font_main;
    const char *lbl = NULL;
    switch (b->control) {
        case MC_PREVIOUS:   lbl = "|<"; break;
        case MC_NEXT:       lbl = ">|"; break;
        case MC_PLAY:       lbl = ">";  break;
        case MC_PAUSE:      lbl = "||"; break;
        case MC_PLAY_PAUSE: lbl = (g_now_playing.state == RF_NP_PLAYING) ? "||" : ">"; break;
        case MC_SHUFFLE:    lbl = "Shf"; break;
        case MC_REPEAT:
            lbl = (g_now_playing.repeat == RF_NP_REPEAT_ONE) ? "R1" :
                  (g_now_playing.repeat == RF_NP_REPEAT_ALL) ? "RA" : "Rep";
            break;
        case MC_VOLUME_DOWN: lbl = tr(STR_VOL_DOWN); break;
        case MC_VOLUME_UP:   lbl = tr(STR_VOL_UP); break;
        case MC_MUTE:
            lbl = (g_now_playing.flags & RF_NP_F_MUTED) ? tr(STR_MUTED) : tr(STR_MUTE);
            break;
        default: lbl = ""; break;
    }
    int tw = fb_text_width_aa(lbl, f);
    fb_draw_text_aa(cx - tw / 2, cy - f->height / 2, lbl, col, f);
}

void ui_now_playing_open(void) {
    pthread_mutex_lock(&s_np_ui_lock);
    s_np_open = true;
    s_np_dragging = false;
    pthread_mutex_unlock(&s_np_ui_lock);
    g_screen_dirty = true;
}

void ui_now_playing_close(void) {
    pthread_mutex_lock(&s_np_ui_lock);
    s_np_open = false;
    s_np_dragging = false;
    pthread_mutex_unlock(&s_np_ui_lock);
    g_screen_dirty = true;
}

bool ui_now_playing_active(void) {
    pthread_mutex_lock(&s_np_ui_lock);
    bool a = s_np_open;
    pthread_mutex_unlock(&s_np_ui_lock);
    return a;
}

void ui_now_playing_render(void) {
    if (!ui_now_playing_active()) return;
    bool is_light = (g_theme.pal.bg > 0x7FFF);
    uint16_t accent = np_accent();
    uint16_t track_col = is_light ? fb_mix(RGB_BG, RGB_TEXT_MUTED, 8) : fb_mix(RGB_BG, RGB_WHITE, 6);
    const font_aa_t *f = g_theme.font_main_base ? g_theme.font_main_base : &g_font_main;
    const font_aa_t *ft = g_theme.font_title ? g_theme.font_title : f;

    fb_fill_rect(0, UI_CONTENT_Y, FB_WIDTH, FB_HEIGHT - UI_CONTENT_Y, RGB_BG);

    /* Top row: back chevron + heading + transient error pill */
    fb_draw_text_aa(NP_BACK_X + 6, NP_HDR_Y + (NP_HDR_H - ft->height) / 2, "<", RGB_WHITE, ft);
    const char *hdr = tr(STR_NOW_PLAYING);
    int hw = fb_text_width_aa(hdr, ft);
    fb_draw_text_aa((FB_WIDTH - hw) / 2, NP_HDR_Y + (NP_HDR_H - ft->height) / 2, hdr, RGB_WHITE, ft);

    uint64_t now = get_monotonic_ms();
    if (g_now_playing.cmd_failed && now < g_now_playing.err_until_ms) {
        const char *em = tr(STR_FAILED);
        int ew = fb_text_width_aa(em, f);
        fb_draw_text_aa(FB_WIDTH - ew - 10, NP_HDR_Y + (NP_HDR_H - f->height) / 2, em, RGB_RED, f);
    }

    if (!np_has_session()) {
        ui_empty(tr(STR_NOTHING_PLAYING), tr(STR_NP_START_HINT), NULL);
        return;
    }

    int dev_idx = np_matching_dev_idx(NULL);

    /* Cover PNG (up to 120x120) or device icon fallback */
    char cov[128];
    np_panel(NP_COVER_X - 2, NP_COVER_Y - 2, NP_COVER_SZ + 4, NP_COVER_SZ + 4, false);
    if (np_cover_path(cov, sizeof(cov)) &&
        blit_png_file(NP_COVER_X, NP_COVER_Y, NP_COVER_SZ, NP_COVER_SZ, cov)) {
        /* drawn */
    } else if (!np_draw_source_icon(NULL, dev_idx, NP_COVER_X + (NP_COVER_SZ - 56) / 2, NP_COVER_Y + (NP_COVER_SZ - 56) / 2, 56)) {
        np_draw_mini_status(FB_WIDTH / 2 - 4, NP_COVER_Y + NP_COVER_SZ / 2, accent, g_now_playing.state);
    }

    /* Title + artist/app */
    char tfit[64], sfit[64];
    const char *title = np_display_title(NULL, dev_idx);
    const char *sub = np_display_subtitle(NULL, dev_idx);
    fb_fit_text_aa(tfit, sizeof(tfit), title, ft, FB_WIDTH - 24);
    int tw = fb_text_width_aa(tfit, ft);
    fb_draw_text_aa((FB_WIDTH - tw) / 2, NP_TEXT_Y, tfit, RGB_WHITE, ft);
    if (sub[0]) {
        fb_fit_text_aa(sfit, sizeof(sfit), sub, f, FB_WIDTH - 24);
        int sw = fb_text_width_aa(sfit, f);
        fb_draw_text_aa((FB_WIDTH - sw) / 2, NP_TEXT_Y + ft->height + 2, sfit, RGB_TEXT_MUTED, f);
    }

    /* Progress bar + times */
    bool has_el = (g_now_playing.flags & RF_NP_F_ELAPSED) != 0;
    bool has_dur = (g_now_playing.flags & RF_NP_F_DURATION) != 0 && g_now_playing.duration_s > 0;
    if (has_el || has_dur) {
        uint32_t el = s_np_dragging ? s_np_drag_sec : (has_el ? np_current_elapsed_s() : 0);
        fb_round(NP_PROG_X, NP_PROG_Y, NP_PROG_W, NP_PROG_H, 3, track_col, track_col);
        if (has_dur) {
            uint32_t clamped = el > g_now_playing.duration_s ? g_now_playing.duration_s : el;
            int fw = (int)((uint64_t)NP_PROG_W * clamped / g_now_playing.duration_s);
            if (fw > 0) fb_round(NP_PROG_X, NP_PROG_Y, fw < 6 ? 6 : fw, NP_PROG_H, 3, accent, accent);
            if (g_now_playing.controls & MC_BIT(MC_SEEK_TO)) {
                int kx = NP_PROG_X + fw - 5;
                if (kx < NP_PROG_X) kx = NP_PROG_X;
                if (kx > NP_PROG_X + NP_PROG_W - 10) kx = NP_PROG_X + NP_PROG_W - 10;
                fb_round(kx, NP_PROG_Y - 2, 10, 10, 5, RGB_WHITE, RGB_WHITE);
            }
            char db[16];
            np_format_time(g_now_playing.duration_s, db, sizeof(db));
            int dw = fb_text_width_aa(db, f);
            fb_draw_text_aa(NP_PROG_X + NP_PROG_W - dw, NP_PROG_Y + 8, db, RGB_TEXT_MUTED, f);
        }
        if (has_el) {
            char eb[16];
            np_format_time(el, eb, sizeof(eb));
            fb_draw_text_aa(NP_PROG_X, NP_PROG_Y + 8, eb, RGB_TEXT_MUTED, f);
        }
    }

    /* Advertised transport buttons */
    np_btn_t ctl[6];
    int nc = np_build_transport_btns(ctl);
    for (int i = 0; i < nc; i++) {
        bool active = (ctl[i].control == MC_PLAY_PAUSE && g_now_playing.state == RF_NP_PLAYING) ||
                      (ctl[i].control == MC_SHUFFLE && (g_now_playing.flags & RF_NP_F_SHUFFLE_ON)) ||
                      (ctl[i].control == MC_REPEAT && g_now_playing.repeat > RF_NP_REPEAT_OFF);
        ui_key(ctl[i].x, ctl[i].y, ctl[i].w, ctl[i].h, active, false);
        np_draw_btn_glyph(&ctl[i], active ? accent : RGB_WHITE);
    }

    /* Volume strip (always sent as hard keys RF_MSG_BUTTON_PRESS) */
    np_btn_t vbtns[3];
    np_build_vol_btns(vbtns);
    for (int i = 0; i < 3; i++) {
        bool muted = (vbtns[i].control == MC_MUTE && (g_now_playing.flags & RF_NP_F_MUTED));
        ui_key(vbtns[i].x, vbtns[i].y, vbtns[i].w, vbtns[i].h, muted, false);
        np_draw_btn_glyph(&vbtns[i], muted ? RGB_RED : RGB_WHITE);
    }
}

static uint32_t np_seek_sec_for_x(int x) {
    if (x < NP_PROG_X) x = NP_PROG_X;
    if (x > NP_PROG_X + NP_PROG_W) x = NP_PROG_X + NP_PROG_W;
    return (uint32_t)((uint64_t)(x - NP_PROG_X) * g_now_playing.duration_s / NP_PROG_W);
}

bool ui_now_playing_touch_down(int x, int y) {
    if (!ui_now_playing_active()) return false;
    if ((g_now_playing.flags & RF_NP_F_DURATION) && g_now_playing.duration_s > 0 &&
        (g_now_playing.controls & MC_BIT(MC_SEEK_TO)) &&
        x >= NP_PROG_X - 6 && x <= NP_PROG_X + NP_PROG_W + 6 &&
        y >= NP_PROG_Y - 10 && y <= NP_PROG_Y + NP_PROG_H + 10) {
        s_np_dragging = true;
        s_np_drag_sec = np_seek_sec_for_x(x);
        g_screen_dirty = true;
        return true;
    }
    return false;
}

bool ui_now_playing_tap(int x, int y) {
    if (!ui_now_playing_active()) return false;
    if (s_np_dragging) return ui_now_playing_touch_up(x, y);
    if (y >= NP_HDR_Y && y < NP_HDR_Y + NP_HDR_H && x < NP_BACK_X + NP_BACK_W + 12) {
        ui_now_playing_close();
        return true;
    }
    if ((g_now_playing.flags & RF_NP_F_DURATION) && g_now_playing.duration_s > 0 &&
        (g_now_playing.controls & MC_BIT(MC_SEEK_TO)) &&
        x >= NP_PROG_X - 6 && x <= NP_PROG_X + NP_PROG_W + 6 &&
        y >= NP_PROG_Y - 10 && y <= NP_PROG_Y + NP_PROG_H + 10) {
        rf_send_media_control(MC_SEEK_TO, 0, (int32_t)np_seek_sec_for_x(x));
        g_screen_dirty = true;
        return true;
    }
    np_btn_t ctl[6];
    int nc = np_build_transport_btns(ctl);
    for (int i = 0; i < nc; i++) {
        if (x >= ctl[i].x && x < ctl[i].x + ctl[i].w && y >= ctl[i].y && y < ctl[i].y + ctl[i].h) {
            int32_t val = (ctl[i].control == MC_SHUFFLE || ctl[i].control == MC_REPEAT) ? -1 : 0;
            rf_send_media_control(ctl[i].control, 0, val);
            g_screen_dirty = true;
            return true;
        }
    }
    np_btn_t vbtns[3];
    np_build_vol_btns(vbtns);
    for (int i = 0; i < 3; i++) {
        if (x >= vbtns[i].x && x < vbtns[i].x + vbtns[i].w && y >= vbtns[i].y && y < vbtns[i].y + vbtns[i].h) {
            rf_send_button_event(vbtns[i].key_code, 1);
            rf_send_button_event(vbtns[i].key_code, 0);
            g_screen_dirty = true;
            return true;
        }
    }
    return true;
}

bool ui_now_playing_touch_move(int x, int y) {
    (void)y;
    if (!ui_now_playing_active() || !s_np_dragging) return false;
    s_np_drag_sec = np_seek_sec_for_x(x);
    g_screen_dirty = true;
    return true;
}

bool ui_now_playing_touch_up(int x, int y) {
    (void)y;
    if (!ui_now_playing_active() || !s_np_dragging) return false;
    s_np_dragging = false;
    s_np_drag_sec = np_seek_sec_for_x(x);
    rf_send_media_control(MC_SEEK_TO, 0, (int32_t)s_np_drag_sec);
    g_screen_dirty = true;
    return true;
}

bool ui_now_playing_key(uint16_t rf_code) {
    if (!ui_now_playing_active()) return false;
    if (rf_code == 0x0225 || rf_code == 0x0224 || rf_code == 0x0094) { /* Back / Exit */
        ui_now_playing_close();
        return true;
    }
    return false;
}
