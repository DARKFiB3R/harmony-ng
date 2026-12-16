/* Screen transitions. Shared with the host renderer, which has no page flipping. */
#include "remote_transition.h"
#include "remote_fb.h"
#include "remote_present.h"
#include "remote_ui.h"

#include <stdatomic.h>
#include <string.h>

#define TRANSITION_TOP   34   /* rows above stay still: the status bar */
#define SLIDE_MS         105
#define SLIDE_LEAD_MS     20  /* show part of the destination on the first frame */
#define FADE_MS          150

enum { SECTION_HOME = 0, SECTION_DEVICES, SECTION_SETTINGS, SECTION_OTHER };

static uint16_t s_from[FB_WIDTH * FB_HEIGHT];
static uint16_t s_to[FB_WIDTH * FB_HEIGHT];
static screen_place_t s_last;
static bool s_have_last = false;
static bool s_hint_back = false;
static atomic_bool s_animating;
static transition_t s_animation;
static uint64_t s_started_ms;

screen_place_t screen_place(void) {
    screen_place_t p = { SECTION_OTHER, 0, (int)g_current_view, false };
    p.overlay = g_is_switching_activity || g_is_syncing_config || g_is_ota_updating || ui_help_active() || ui_sleep_active() ||
                g_key_hint_pending || g_link_panel_open || ui_charging_page_active();
    switch (g_current_view) {
        case VIEW_ACTIVITIES: p.section = SECTION_HOME; p.depth = 0; break;
        case VIEW_DEVICES:
        case VIEW_NUMPAD:
        case VIEW_FAVORITES:
        case VIEW_GESTURES: {
            ui_view_t pages[3];
            int count = activity_page_order(pages);
            ui_view_t target = g_current_view == VIEW_GESTURES ? VIEW_DEVICES : g_current_view;
            p.section = SECTION_HOME;
            p.depth = 1;
            for (int i = 0; i < count; i++) {
                if (pages[i] == target) p.depth = i + 1;
            }
            if (g_current_view == VIEW_GESTURES) p.depth++;
            break;
        }
        case VIEW_DEVICE_BROWSER:
            p.section = SECTION_DEVICES;
            p.depth = g_browse_dev >= 0 ? 1 : 0;
            p.id = g_browse_dev;
            break;
        case VIEW_SETTINGS:
            p.section = SECTION_SETTINGS;
            p.id = (int)g_settings_subview;
            p.depth = g_settings_subview == SETTINGS_VIEW_CATEGORIES ? 0
                    : (g_settings_subview == SETTINGS_VIEW_THEME_SCHEDULE || g_settings_subview == SETTINGS_VIEW_REBOOT || g_settings_subview == SETTINGS_VIEW_FACTORY_RESET ||
                       g_settings_subview == SETTINGS_VIEW_SUSPEND) ? 2 : 1;
            break;
        case VIEW_PAIRING:    p.section = SECTION_SETTINGS; p.depth = 2; p.id = 100; break;
        default: break;
    }
    return p;
}

transition_t transition_between(screen_place_t from, screen_place_t to) {
    if (from.overlay || to.overlay) return TRANSITION_NONE;
    if (from.section == to.section && from.depth == to.depth && from.id == to.id) return TRANSITION_NONE;
    if (from.section != to.section || from.depth == to.depth) return TRANSITION_FADE;
    return to.depth > from.depth ? TRANSITION_PUSH : TRANSITION_POP;
}

void transition_hint_back(void) {
    s_hint_back = true;
}

void transition_reset(void) {
    pthread_mutex_lock(&g_render_mutex);
    s_have_last = false;
    s_hint_back = false;
    s_animating = false;
    pthread_mutex_unlock(&g_render_mutex);
}

/* a/32 of t over (32-a)/32 of f, for both RGB565 pixels at once */
static inline uint16_t blend565(uint16_t f, uint16_t t, uint32_t a) {
    uint32_t fe = (f | ((uint32_t)f << 16)) & 0x07E0F81F;
    uint32_t te = (t | ((uint32_t)t << 16)) & 0x07E0F81F;
    uint32_t r = ((fe * (32 - a) + te * a) >> 5) & 0x07E0F81F;
    return (uint16_t)(r | (r >> 16));
}

void transition_compose(transition_t t, const uint16_t *from, const uint16_t *to, uint16_t *out, int progress) {
    if (progress < 0) progress = 0;
    if (progress > 256) progress = 256;
    memcpy(out, to, sizeof(uint16_t) * FB_WIDTH * TRANSITION_TOP);
    int shift = FB_WIDTH * progress / 256;
    uint32_t a = (uint32_t)progress / 8;
    for (int y = TRANSITION_TOP; y < FB_HEIGHT; y++) {
        const uint16_t *f = from + y * FB_WIDTH, *n = to + y * FB_WIDTH;
        uint16_t *o = out + y * FB_WIDTH;
        if (t == TRANSITION_PUSH) {
            /* The old screen moves left and the new one follows it in from the right */
            memcpy(o, f + shift, sizeof(uint16_t) * (FB_WIDTH - shift));
            memcpy(o + FB_WIDTH - shift, n, sizeof(uint16_t) * shift);
        } else if (t == TRANSITION_POP) {
            memcpy(o, n + FB_WIDTH - shift, sizeof(uint16_t) * shift);
            memcpy(o + shift, f, sizeof(uint16_t) * (FB_WIDTH - shift));
        } else if (t == TRANSITION_FADE) {
            for (int x = 0; x < FB_WIDTH; x++) o[x] = blend565(f[x], n[x], a);
        } else {
            memcpy(o, n, sizeof(uint16_t) * FB_WIDTH);
        }
    }
}

/* Ease-out cubic of t/dur, scaled to 0..256 */
static int eased(uint64_t t, uint32_t dur) {
    float p = 1.0f - (float)t / (float)dur;
    return (int)(256.0f * (1.0f - p * p * p));
}

transition_t transition_prepare(screen_place_t place) {
    transition_t t = TRANSITION_NONE;
    bool same = s_have_last && s_last.section == place.section && s_last.depth == place.depth && s_last.id == place.id;
    if (s_have_last && !same && fb_can_animate()) {
        t = transition_between(s_last, place);
        if (t != TRANSITION_NONE && s_hint_back) t = TRANSITION_POP;
    }
    if (!same || place.overlay || !fb_can_animate()) s_animating = false;
    if (!same) s_hint_back = false;
    s_last = place;
    s_have_last = true;
    /* g_backbuffer still holds the frame on screen */
    if (t != TRANSITION_NONE) memcpy(s_from, g_backbuffer, sizeof(s_from));
    return t;
}

bool transition_active(void) {
    return s_animating;
}

/* The caller has g_render_mutex. Leave the composed frame in g_backbuffer so a
 * second swipe can use the visible frame as its starting point. */
static bool transition_frame(void) {
    uint64_t now = get_monotonic_ms();
    uint64_t elapsed = now - s_started_ms + (s_animation == TRANSITION_FADE ? 0 : SLIDE_LEAD_MS);
    uint32_t dur = s_animation == TRANSITION_FADE ? FADE_MS : SLIDE_MS;
    uint64_t t0 = get_monotonic_us();
    if (elapsed >= dur) {
        memcpy(g_backbuffer, s_to, sizeof(s_to));
        s_animating = false;
    } else {
        transition_compose(s_animation, s_from, s_to, g_backbuffer, eased(elapsed, dur));
    }
    uint64_t t1 = get_monotonic_us();
    bool flipped = fb_present(g_backbuffer);
    if (frame_timing_enabled()) {
        frame_timing_t ft = { "transition", g_theme.name, home_layout_name(),
                              (uint32_t)(t1 - t0), (uint32_t)(get_monotonic_us() - t1), flipped, 0, 0 };
        frame_timing_record(&ft);
    }
    return flipped;
}

bool transition_present(transition_t t) {
    memcpy(s_to, g_backbuffer, sizeof(s_to));
    if (t != TRANSITION_NONE) {
        s_animation = t;
        s_started_ms = get_monotonic_ms();
        s_animating = true;
    }
    return transition_frame();
}

void transition_tick(void) {
    pthread_mutex_lock(&g_render_mutex);
    if (s_animating && g_screen_on) transition_frame();
    pthread_mutex_unlock(&g_render_mutex);
}

void transition_finish(void) {
    if (!s_animating) return;
    pthread_mutex_lock(&g_render_mutex);
    if (s_animating && g_screen_on) {
        memcpy(g_backbuffer, s_to, sizeof(s_to));
        s_animating = false;
        fb_present(g_backbuffer);
    }
    pthread_mutex_unlock(&g_render_mutex);
}
