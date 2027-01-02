/*
 * test_remote_settings_screens.c - the Settings pages as drawn and as tapped.
 *
 *  1. Every Settings page is drawn in every language; each text box (fb_draw_text_aa, wrapped)
 *     must stay on the screen and must not run into another text on the same rows. Labels used
 *     to be drawn at full width under the right-aligned value or badge.
 *  2. Rows have room for a finger. Each pixel of the list must select the row drawn there,
 *     and tapping a gap must never activate a neighbouring item.
 *  3. Back and Cancel return focus to the row that opened the child page.
 *  4. The navigation keys are set per activity at the Hub: the TOUCH page has no switch for them,
 *     and the prompt that names the Select key fits on the notice's one line in every language;
 *     so does every other text that goes to show_notice(), in its buffer too.
 *  5. The Restart remote page says on battery that the restart is not a full one, on external power
 *     (a wall charger too) that it takes a few seconds; both fit in every language.
 *  6. With Breadcrumbs on, the row last chosen on each page stays lit after a touch.
 *
 * Linked with --wrap for text, row and key drawing and settings actions.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "remote/remote_state.h"
#include "remote/remote_ui.h"
#include "remote/remote_rf.h"
#include "remote/remote_rf_ota.h"
#include "remote/remote_fb.h"
#include "remote/remote_input.h"
#include "remote/remote_i18n.h"
#include "remote/remote_config.h"

static int s_fail;

/* ---- text boxes ---- */
#define MAX_BOXES 128
static struct { int x, y, w, h; char text[64]; } s_box[MAX_BOXES];
static int s_boxes;

void __real_fb_draw_text_aa(int x, int y, const char *text, uint16_t fg, const font_aa_t *font);
void __wrap_fb_draw_text_aa(int x, int y, const char *text, uint16_t fg, const font_aa_t *font) {
    if (text && font && text[0] && s_boxes < MAX_BOXES) {
        s_box[s_boxes].x = x;
        s_box[s_boxes].y = y;
        s_box[s_boxes].w = fb_text_width_aa(text, font);
        s_box[s_boxes].h = font->height;
        snprintf(s_box[s_boxes].text, sizeof(s_box[0].text), "%s", text);
        s_boxes++;
    }
    __real_fb_draw_text_aa(x, y, text, fg, font);
}

/* ---- cards ---- */
#define MAX_CARDS 32
static struct { int y, h; bool lit; } s_card[MAX_CARDS];
static int s_cards;

static void record_target(int x, int y, int w, int h, bool lit) {
    if (x == 8 && w == FB_WIDTH - 16 && s_cards < MAX_CARDS) {
        s_card[s_cards].y = y;
        s_card[s_cards].h = h;
        s_card[s_cards].lit = lit;
        s_cards++;
    }
}
void __real_ui_key(int x, int y, int w, int h, bool focus, bool press);
void __wrap_ui_key(int x, int y, int w, int h, bool focus, bool press) {
    record_target(x, y, w, h, focus);
    __real_ui_key(x, y, w, h, focus, press);
}
void __real_ui_row(int x, int y, int w, int h, bool focus, bool press, bool rule);
void __wrap_ui_row(int x, int y, int w, int h, bool focus, bool press, bool rule) {
    record_target(x, y, w, h, focus);
    __real_ui_row(x, y, w, h, focus, press, rule);
}

/* ---- the key lights a tap writes ---- */
static int s_light_updates;
void __real_update_btn_backlight(bool screen_on);
void __wrap_update_btn_backlight(bool screen_on) {
    s_light_updates++;
    __real_update_btn_backlight(screen_on);
}

static int s_action = -2;
static bool s_pass_actions;
void __real_execute_settings_action(int idx);
void __wrap_execute_settings_action(int idx) {
    s_action = idx;
    if (s_pass_actions) __real_execute_settings_action(idx);
}

static const char *page_name(int v) {
    if (v == -1) return "OTA";
    static const char *names[] = { "categories", "config", "display", "touch", "power", "system", "update",
                                   "factory reset", "reboot", "suspend", "schedule", "theme picker" };
    return v >= 0 && v < (int)(sizeof(names) / sizeof(names[0])) ? names[v] : "?";
}

/* The images a page asks for (linked with --wrap=blit_png_file): the rows' icons */
bool __real_blit_png_file(int dst_x, int dst_y, int target_w, int target_h, const char *filepath);
static char s_image[32][160];
static int s_images;
bool __wrap_blit_png_file(int dst_x, int dst_y, int target_w, int target_h, const char *filepath) {
    if (s_images < 32) snprintf(s_image[s_images++], sizeof(s_image[0]), "%s", filepath ? filepath : "");
    return __real_blit_png_file(dst_x, dst_y, target_w, target_h, filepath);
}

static int image_requests(const char *name) {
    int n = 0;
    for (int i = 0; i < s_images; i++)
        if (strstr(s_image[i], name)) n++;
    return n;
}

static void draw_page(int page) {
    s_images = 0;
    g_current_view = VIEW_SETTINGS;
    g_settings_subview = (settings_subview_t)page;
    g_selected_sub_item = 0;
    g_selected_category = 0;
    s_boxes = 0;
    s_cards = 0;
    memset(g_fb_mem, 0, FB_SIZE);
    render_settings_screen();
}

static void check_text(int page, remote_lang_t lang) {
    for (int a = 0; a < s_boxes; a++) {
        if (s_box[a].y < (page == -1 ? 0 : UI_CONTENT_Y) || s_box[a].y + s_box[a].h > FB_HEIGHT) {
            printf("[-] %s, %s: \"%s\" y %d..%d is off the page\n", remote_lang_code(lang), page_name(page),
                   s_box[a].text, s_box[a].y, s_box[a].y + s_box[a].h);
            s_fail = 1;
        }
        if (((page >= SETTINGS_VIEW_FACTORY_RESET && page <= SETTINGS_VIEW_SUSPEND) || page == SETTINGS_VIEW_RADIO) &&
            strstr(s_box[a].text, "...")) {
            printf("[-] %s, %s: incomplete warning \"%s\"\n", remote_lang_code(lang), page_name(page), s_box[a].text);
            s_fail = 1;
        }
        if (s_box[a].x < 0 || s_box[a].x + s_box[a].w > FB_WIDTH) {
            printf("[-] %s, %s: \"%s\" x %d..%d is off the screen\n", remote_lang_code(lang), page_name(page),
                   s_box[a].text, s_box[a].x, s_box[a].x + s_box[a].w);
            s_fail = 1;
        }
        for (int b = a + 1; b < s_boxes; b++) {
            bool rows = s_box[a].y < s_box[b].y + s_box[b].h - 3 && s_box[b].y < s_box[a].y + s_box[a].h - 3;
            bool cols = s_box[a].x < s_box[b].x + s_box[b].w && s_box[b].x < s_box[a].x + s_box[a].w;
            if (rows && cols) {
                printf("[-] %s, %s: \"%s\" x %d..%d runs into \"%s\" x %d..%d\n", remote_lang_code(lang), page_name(page),
                       s_box[a].text, s_box[a].x, s_box[a].x + s_box[a].w, s_box[b].text, s_box[b].x,
                       s_box[b].x + s_box[b].w);
                s_fail = 1;
            }
        }
    }
}

static void expect_text(const char *expected) {
    for (int i = 0; i < s_boxes; i++)
        if (strcmp(s_box[i].text, expected) == 0) return;
    printf("[-] Missing UI text in %s: %s\n", remote_lang_code(g_language), expected);
    s_fail = 1;
}

static void check_update_overlay(void) {
    const remote_str_id_t captions[] = {
        STR_RECEIVING_OVER_RF, STR_OTA_CHECKING, STR_OTA_INSTALLING, STR_OTA_INSTALLED
    };
    g_is_ota_updating = true;
    g_ota_total_bytes = 4096;
    g_ota_received_bytes = 1024;
    for (int i = OTA_RECEIVING; i <= OTA_RESTARTING; ++i) {
        g_ota_last_packet_ms = get_monotonic_ms();
        ota_publish_progress((ota_stage_t)i);
        s_boxes = 0;
        render_frame();
        check_text(-1, g_language);
        if (g_language == REMOTE_LANG_EN) {
            expect_text(tr(captions[i]));
            expect_text(tr(STR_DO_NOT_POWER_OFF));
            if (i == OTA_RECEIVING) {
                expect_text("25%");
                expect_text("1 / 4 KB");
            }
        }
    }
    g_is_ota_updating = false;
}

static void check_settings_layout(void) {
    /* 1. Text fits, with every badge shown */
    g_update_config_available = true;
    g_update_ota_available = true;
    snprintf(g_hub_ota_version, sizeof(g_hub_ota_version), "%s", "99.0.0");
    for (int lang = 0; lang < REMOTE_LANG_COUNT; lang++) {
        g_language = (remote_lang_t)lang;
        for (int size = RF_FONT_NORMAL; size <= RF_FONT_XLARGE; size++) {
            g_font_size = size;
            theme_apply_font_size(size);
            for (int page = SETTINGS_VIEW_CATEGORIES; page <= SETTINGS_VIEW_THEME_SCHEDULE; page++) {
                draw_page(page);
                check_text(page, g_language);
            }
            check_update_overlay();
            draw_page(SETTINGS_VIEW_RADIO);
            check_text(SETTINGS_VIEW_RADIO, g_language);
            g_factory_reset_stage = 1;
            draw_page(SETTINGS_VIEW_FACTORY_RESET);
            check_text(SETTINGS_VIEW_FACTORY_RESET, g_language);
            g_factory_reset_stage = 0;
        }
        g_font_size = RF_FONT_NORMAL;
        theme_apply_font_size(g_font_size);
        /* The capacitive keys are named as printed: Activities and Devices on the Elite family (and
         * when the skin is unknown), a star and a house on every other skin */
        const uint8_t skins[] = { 0, RF_SKIN_ELITE, RF_SKIN_950, RF_SKIN_PRO_2400, RF_SKIN_ULTIMATE,
                                  RF_SKIN_ULTIMATE_ONE, RF_SKIN_ULTIMATE_HOME_A, RF_SKIN_ULTIMATE_HOME_B, 0x63 };
        for (size_t k = 0; k < sizeof(skins); k++) {
            g_remote_skin_id = skins[k];
            const bool printed = k < 4;
            for (int original = 0; original <= 1; original++) {
                g_theme.footer_navigation = original;
                for (int activities = 0; activities <= 1; activities++) {
                    g_home_key_activities = original ? !activities : activities;
                    g_original_home_activities = original ? activities : !activities;
                    draw_page(SETTINGS_VIEW_TOUCH);
                    check_text(SETTINGS_VIEW_TOUCH, g_language);
                    /* Classic: the Touch keys row asks for the Devices icon too; the last row for the
                     * Devices icon on the Elite family, the house on the others */
                    const int devices = image_requests("footer/devices.png"), house = image_requests("footer/wiihome.png");
                    if (devices != (printed ? 2 : 1) || house != (printed ? 0 : 1)) {
                        printf("[-] skin 0x%02X: the Touch page asks for %d Devices and %d house icons\n",
                               skins[k], devices, house);
                        s_fail = 1;
                    }
                    expect_text(tr(printed ? STR_DEVICES_KEY : STR_HOME_KEY));
                    expect_text(tr(activities ? STR_ACTIVITIES : STR_DEVICES));
                    s_boxes = 0;
                    render_key_hint();
                    expect_text(tr(printed ? STR_KEY_HINT_ACTIVITIES : STR_KEY_HINT_STAR));
                    expect_text(tr(activities ? (printed ? STR_KEY_HINT_DEVICES_ACTIVITIES : STR_KEY_HINT_HOME_ACTIVITIES)
                                              : (printed ? STR_KEY_HINT_DEVICES : STR_KEY_HINT_HOME_DEVICES)));
                    const char *menu = tr(original ? (printed ? STR_ORIGINAL_MENU_HINT : STR_ORIGINAL_MENU_HINT_STAR)
                                                   : (printed ? STR_KEY_HINT_MENU : STR_KEY_HINT_MENU_STAR));
                    /* a hint wider than the row wraps onto two lines, two texts here (the Hebrew Original one) */
                    if (fb_text_width_aa(menu, g_theme.font_main_base) <= 216) expect_text(menu);
                }
            }
        }
        g_remote_skin_id = 0;
        g_theme.footer_navigation = false;
        g_original_home_activities = true;
        g_home_key_activities = false;
    }
    if (!s_fail) printf("[+] Settings pages: every text fits beside its value or badge, in every language\n");
    g_language = (remote_lang_t)0;

    /* 2. Taps */
    int tap_fail = 0;
    for (int page = SETTINGS_VIEW_CATEGORIES; page <= SETTINGS_VIEW_THEME_SCHEDULE; page++) {
        draw_page(page);
        int n = page == SETTINGS_VIEW_CATEGORIES ? 6 : get_settings_sub_count();
        if (s_cards != n || n > 8) {
            printf("[-] %s: %d cards drawn for %d items\n", page_name(page), s_cards, n);
            tap_fail = 1;
            continue;
        }
        int bottom = UI_CONTENT_Y;
        for (int i = 0; i < n; i++) {
            int y = s_card[i].y, h = s_card[i].h;
            int min_gap = n == 2 ? 10 : 1;
            int min_h = n > 7 ? 29 : (n > 6 ? 34 : 38);
            if (h < min_h || y < bottom + (i ? min_gap : 0) || y + h > FB_HEIGHT - 5) {
                printf("[-] %s: cramped row %d at y=%d, height %d, previous bottom %d\n",
                       page_name(page), i, y, h, bottom);
                tap_fail = 1;
            }
            bottom = y + h;
        }
        for (int y = UI_CONTENT_Y; y < FB_HEIGHT; y++) {
            int want = -1;
            for (int i = 0; i < n; i++) {
                if (y >= s_card[i].y && y < s_card[i].y + s_card[i].h) want = i;
            }
            g_settings_subview = (settings_subview_t)page;
            g_current_view = VIEW_SETTINGS;
            s_action = -1;
            g_touch_down_x = 120;
            g_touch_down_y = y;
            handle_screen_touch_tap(120, y);
            if (s_action != want) {
                printf("[-] %s: a tap at y=%d selects item %d, the card drawn there is item %d\n", page_name(page), y,
                       s_action, want);
                tap_fail = 1;
                break;
            }
        }
    }
    if (!tap_fail) printf("[+] Settings pages: every tap selects the card it lands on\n");
    s_fail |= tap_fail;
}

static void check_return(settings_subview_t parent, int item, settings_subview_t child) {
    const int keys[] = { 0, 158, 149, 202 }; /* Cancel or heading, Back, both previous-tab keys */
    for (size_t i = 0; i < sizeof(keys)/sizeof(keys[0]); i++) {
        g_current_view = VIEW_SETTINGS;
        g_settings_subview = parent;
        g_selected_sub_item = item;
        __real_execute_settings_action(item);
        int expected = 0;
        if (child == SETTINGS_VIEW_THEME_PICKER) {
            const char *selected = item == SETTINGS_DAY ? g_theme_day :
                                   item == SETTINGS_NIGHT ? g_theme_night : g_theme_manual;
            for (int j = 0; j < get_settings_sub_count(); j++)
                if (settings_theme_choice(j) && !strcmp(settings_theme_choice(j), selected)) expected = j;
        }
        int row = -1;
        s_cards = s_boxes = 0;
        render_settings_parent();
        if (settings_parent(&row) != parent || row != item) {
            printf("[-] %s swipe preview went to the wrong parent or row\n", page_name(child));
            s_fail = 1;
        }
        if (g_settings_subview != child || g_selected_sub_item != expected) {
            printf("[-] %s item %d did not open %s with safe initial focus\n",
                   page_name(parent), item, page_name(child));
            s_fail = 1;
            return;
        }
        if (child == SETTINGS_VIEW_FACTORY_RESET) {
            __real_execute_settings_action(1); /* First warning only. Never confirm the reset. */
            if (g_factory_reset_stage != 1 || g_selected_sub_item != 0) s_fail = 1;
        }
        if (keys[i]) handle_navigation_key(keys[i], 1);
        else if (child == SETTINGS_VIEW_THEME_SCHEDULE || child == SETTINGS_VIEW_THEME_PICKER) ui_go_back();
        else __real_execute_settings_action(0);
        if (g_current_view != VIEW_SETTINGS || g_settings_subview != parent ||
            g_selected_sub_item != item || g_factory_reset_stage || g_suspend_countdown_start_ms) {
            printf("[-] Back from %s (key %d): expected %s row %d\n",
                   page_name(child), keys[i], page_name(parent), item);
            s_fail = 1;
        }
    }
}

static void put_power_source(const char *source) {
    const char *md = getenv("HARMONY_MOCK_DIR");
    char p[400];
    snprintf(p, sizeof(p), "%s/sysfs/powersource", md && md[0] ? md : "/tmp/harmony_mock");
    FILE *f = fopen(p, "w");
    if (!f) {
        printf("[-] cannot write %s\n", p);
        s_fail = 1;
        return;
    }
    fputs(source, f);
    fclose(f);
}

static bool drawn(const char *text) {
    for (int i = 0; i < s_boxes; i++)
        if (strcmp(s_box[i].text, text) == 0) return true;
    return false;
}

static void check_restart_page(void) {
    static const struct { const char *source; bool full; } sources[] = {
        {"battery", false}, {"cradle", true}, {"usb", true}, {"wall_adapter", true},
    };
    remote_lang_t lang_was = g_language;
    int failed = s_fail;
    for (size_t i = 0; i < sizeof(sources) / sizeof(sources[0]); i++) {
        put_power_source(sources[i].source);
        for (int lang = 0; lang < REMOTE_LANG_COUNT; lang++) {
            g_language = (remote_lang_t)lang;
            draw_page(SETTINGS_VIEW_REBOOT);
            check_text(SETTINGS_VIEW_REBOOT, g_language);
            if (remote_lang_is_rtl()) continue; /* drawn in visual order: only the fit is checked */
            bool full = drawn(tr(STR_DETAIL_DEVICE_REBOOTS_IN_A_FEW_SECONDS));
            bool partial = drawn(tr(STR_DETAIL_BATTERY_NO_FULL_RESTART));
            if (full != sources[i].full || partial == sources[i].full) {
                printf("[-] %s, %s: Restart remote page says full=%d partial=%d\n", remote_lang_code(g_language),
                       sources[i].source, full, partial);
                s_fail = 1;
            }
        }
    }
    g_language = lang_was;
    if (s_fail == failed) printf("[+] Restart remote page: says on battery that it is no full restart, on every other source not\n");
}

/* ---- Breadcrumbs ---- */
static void hide_focus(void) {   /* a touch hides the keys' focus */
    ui_press_begin();
    ui_press_cancel();
}

/* The one lit row on the drawn page, -1 for none, -2 for more than one */
static int lit_row(void) {
    s_cards = 0;
    render_settings_screen();
    int lit = -1;
    for (int i = 0; i < s_cards; i++)
        if (s_card[i].lit) lit = lit == -1 ? i : -2;
    return lit;
}

static void expect_eq(const char *what, int got, int want) {
    if (got != want) {
        printf("[-] %s: %d, expected %d\n", what, got, want);
        s_fail = 1;
    }
}

static void check_breadcrumbs(void) {
    int failed = s_fail;
    g_touch_enabled = true;   /* with the touchscreen off the keys' focus always shows */
    g_current_view = VIEW_SETTINGS;
    g_settings_subview = SETTINGS_VIEW_TOUCH;
    memset(g_settings_crumbs, 0, sizeof(g_settings_crumbs));
    g_breadcrumbs = false;

    /* 1. Choosing a row remembers it, whether Breadcrumbs is on or not */
    bool cap = g_cap_buttons_enabled;
    s_pass_actions = true;
    execute_settings_action(1);
    execute_settings_action(1);
    s_pass_actions = false;
    expect_eq("touch keys toggled twice", g_cap_buttons_enabled, cap);
    expect_eq("remembered row", settings_crumb(SETTINGS_VIEW_TOUCH), 1);

    /* 2. Off, a touch leaves nothing lit; on, the chosen row stays lit, on every page */
    hide_focus();
    expect_eq("lit row after a touch, Breadcrumbs off", lit_row(), -1);
    g_breadcrumbs = true;
    expect_eq("lit row after a touch, Breadcrumbs on", lit_row(), 1);
    g_settings_crumbs[SETTINGS_VIEW_CATEGORIES] = 3 + 1;
    g_settings_subview = SETTINGS_VIEW_CATEGORIES;
    expect_eq("Categories trail", lit_row(), 3);
    g_settings_subview = SETTINGS_VIEW_POWER;
    expect_eq("a page with no chosen row", lit_row(), -1);
    g_settings_subview = SETTINGS_VIEW_REBOOT;
    g_settings_crumbs[SETTINGS_VIEW_REBOOT] = 1;
    expect_eq("confirmation pages keep no trail", lit_row(), -1);
    g_settings_crumbs[SETTINGS_VIEW_REBOOT] = 0;

    /* 3. The keys' focus wins over the trail while it shows */
    g_settings_subview = SETTINGS_VIEW_TOUCH;
    g_selected_sub_item = 3;
    ui_local_key_used();
    expect_eq("focus over the trail", lit_row(), 3);

    /* 4. The trail is written as one number per page and read back */
    char saved[SETTINGS_VIEW_COUNT * 4 + 1];
    settings_crumbs_format(saved, sizeof(saved));
    memset(g_settings_crumbs, 0, sizeof(g_settings_crumbs));
    settings_crumbs_parse(saved);
    expect_eq("Touch after reading back", settings_crumb(SETTINGS_VIEW_TOUCH), 1);
    expect_eq("Categories after reading back", settings_crumb(SETTINGS_VIEW_CATEGORIES), 3);
    settings_crumbs_parse("x,9999,-3");
    expect_eq("a damaged line is ignored", settings_crumb(SETTINGS_VIEW_CATEGORIES), -1);

    g_breadcrumbs = false;
    memset(g_settings_crumbs, 0, sizeof(g_settings_crumbs));
    if (s_fail == failed) printf("[+] Breadcrumbs: the row last chosen on each page stays lit after a touch\n");
}

int main(void) {
    g_fb_size = FB_SIZE;
    g_fb_mem = (uint16_t *)calloc(1, FB_SIZE);
    if (!g_fb_mem) return 1;
    g_screen_on = true;
    g_touch_enabled = true;
    g_key_hint_pending = false; /* First-use instructions have already been dismissed in Settings. */
    g_rf_fd = -1;
    snprintf(g_battery_info.powersource, sizeof(g_battery_info.powersource), "%s", "battery");

    /* Exercise both control styles in the asset-free mock too. */
    bool original = g_theme.glass_controls;
    for (int glass = 0; glass <= 1; glass++) {
        g_theme.glass_controls = glass;
        check_settings_layout();
    }
    g_theme.glass_controls = original;

    g_btn_backlight_level = 4;
    g_settings_subview = SETTINGS_VIEW_DISPLAY;
    s_light_updates = 0;
    __real_execute_settings_action(SETTINGS_DISPLAY_KEYS_LEVEL);
    int after_4 = g_btn_backlight_level;
    __real_execute_settings_action(SETTINGS_DISPLAY_KEYS_LEVEL);
    if (after_4 != 5 || g_btn_backlight_level != 1) {
        printf("[-] Key Backlight Level: taps from 4 gave %d and %d, not 5 and 1\n", after_4, g_btn_backlight_level);
        s_fail = 1;
    }
    if (s_light_updates != 2) {
        printf("[-] Key Backlight Level: two taps set the key lights %d times\n", s_light_updates);
        s_fail = 1;
    }
    s_pass_actions = true;
    snprintf(g_battery_info.powersource, sizeof(g_battery_info.powersource), "%s", "usb");
    for (int paired = 0; paired <= 1; paired++) {
        g_pairing_state = paired ? 2 : 0;
        check_return(SETTINGS_VIEW_POWER, SETTINGS_POWER_SUSPEND_ITEM, SETTINGS_VIEW_SUSPEND);
        check_return(SETTINGS_VIEW_DISPLAY, SETTINGS_DISPLAY_THEME, SETTINGS_VIEW_THEME_SCHEDULE);
        /* Back restores the source row for each entry into the picker. */
        check_return(SETTINGS_VIEW_THEME_SCHEDULE, SETTINGS_COLOUR, SETTINGS_VIEW_THEME_PICKER);
        check_return(SETTINGS_VIEW_THEME_SCHEDULE, SETTINGS_DAY, SETTINGS_VIEW_THEME_PICKER);
        check_return(SETTINGS_VIEW_THEME_SCHEDULE, SETTINGS_NIGHT, SETTINGS_VIEW_THEME_PICKER);
        check_return(SETTINGS_VIEW_SYSTEM, SETTINGS_SYSTEM_REBOOT, SETTINGS_VIEW_REBOOT);
        check_return(SETTINGS_VIEW_SYSTEM, SETTINGS_SYSTEM_RESET, SETTINGS_VIEW_FACTORY_RESET);
    }
    if (!s_fail) printf("[+] Settings pages: Cancel and Back restore focus and clear pending actions\n");

    /* 4. The navigation keys are set per activity at the Hub: the TOUCH page has no switch for them,
     * and the prompt that names the Select key fits on one line in every language */
    bool keys_fit = true;
    for (int lang = 0; lang < REMOTE_LANG_COUNT; lang++) {
        char prompt[96];
        snprintf(prompt, sizeof(prompt), tr_lang(STR_PRESS_KEY_TO_CONFIRM, (remote_lang_t)lang), nav_key_label(0x0FF3));
        int w = fb_text_width_aa(prompt, &g_font_main);
        if (w > FB_WIDTH - 8 || strlen(prompt) >= sizeof(g_notice_msg)) {
            printf("[-] %s: \"%s\" is %d px, %zu bytes (%d px, %zu bytes fit)\n", remote_lang_code((remote_lang_t)lang),
                   prompt, w, strlen(prompt), FB_WIDTH - 8, sizeof(g_notice_msg) - 1);
            keys_fit = false;
        }
    }
    /* Every text that goes to show_notice() fits its buffer and, in the base face the notice steps
     * down to, its one line. */
    static const remote_str_id_t notices[] = {
        STR_APP_FAILED, STR_DETAIL_BUSY_SUSPEND_AFTER_THE_TRANSFER, STR_DETAIL_SUSPENDING_SYSTEM,
        STR_DETAIL_UNPLUG_USB_FIRST, STR_EDIT_WEBUI_NOTICE, STR_HA_AWAY, STR_HA_NOT_SENT,
        STR_IR_LEARN_SEND_FAILED, STR_IR_LEARN_UNAVAILABLE, STR_NOTICE_ALREADY_ACTIVE,
        STR_NOTICE_CHECKING_UPDATES, STR_NOTICE_DEBUG_OFF, STR_NOTICE_DEBUG_ON, STR_NOTICE_HUB_NOT_CONNECTED,
        STR_NOTICE_HUB_UNPAIRED, STR_NOTICE_LANG_CHANGED, STR_NOTICE_LOW_BATTERY_OTA,
        STR_NOTICE_NAV_MOVED, STR_NOTICE_NAV_DPAD, STR_NOTICE_NOT_PAIRED_FIRST, STR_NOTICE_NO_STOCK_KERNEL, STR_NOTICE_REQUESTING_OTA,
        STR_NOTICE_RESET_MISSING, STR_NOTICE_RESTORING, STR_NOTICE_RF_UNAVAILABLE, STR_NOTICE_SYNCING,
        STR_NOTICE_REBOOTING, STR_NOTICE_RESTARTING, STR_NO_GESTURES, STR_PRESS_AGAIN_TO_CONFIRM,
        STR_PRESS_AGAIN_TO_RESEND_OFF, STR_RESTARTING_ACTIVITY, STR_SENDING_POWER_OFF_AGAIN,
        STR_TAP_AGAIN_TO_CONFIRM, STR_OTA_CHECK_FAILED, STR_OTA_INSTALL_FAILED, STR_OTA_INTERRUPTED,
        STR_UNPAIR_NO_ANSWER, STR_UPDATE_IN_PROGRESS, STR_RADIO_DONE, STR_RADIO_FAILED, STR_RADIO_UNKNOWN,
        STR_RADIO_UNAVAILABLE,
    };
    const font_aa_t *base = g_theme.font_main_base ? g_theme.font_main_base : &g_font_main;
    for (size_t n = 0; n < sizeof(notices) / sizeof(notices[0]); n++) {
        for (int lang = 0; lang < REMOTE_LANG_COUNT; lang++) {
            const char *text = tr_lang(notices[n], (remote_lang_t)lang);
            int w = fb_text_width_aa(text, base);
            if (w > FB_WIDTH - 26 || strlen(text) >= sizeof(g_notice_msg)) {
                printf("[-] notice %s: \"%s\" is %d px, %zu bytes (%d px, %zu bytes fit)\n",
                       remote_lang_code((remote_lang_t)lang), text, w, strlen(text), FB_WIDTH - 26,
                       sizeof(g_notice_msg) - 1);
                keys_fit = false;
            }
        }
    }
    /* The lines of the Learn infrared page fit in the base face it steps down to. */
    static const remote_str_id_t learn_lines[] = {
        STR_IR_LEARN_POINT, STR_IR_LEARN_PRESS_ONCE, STR_IR_LEARN_PRESS_AGAIN, STR_IR_LEARN_WEAK,
        STR_IR_LEARN_SECONDS, STR_IR_LEARN_LEARNED, STR_IR_LEARN_DETAILS, STR_IR_LEARN_SAVING,
        STR_IR_LEARN_SAVED, STR_IR_LEARN_SAVED_LATER, STR_IR_LEARN_TIMEOUT, STR_IR_LEARN_FAILED,
        STR_IR_LEARN_NO_RECEIVER,
    };
    for (size_t n = 0; n < sizeof(learn_lines) / sizeof(learn_lines[0]); n++) {
        for (int lang = 0; lang < REMOTE_LANG_COUNT; lang++) {
            char text[96];
            const char *line = tr_lang(learn_lines[n], (remote_lang_t)lang);
            if (learn_lines[n] == STR_IR_LEARN_SECONDS) snprintf(text, sizeof(text), line, 30);
            else if (learn_lines[n] == STR_IR_LEARN_DETAILS) snprintf(text, sizeof(text), line, 38u, 20u, 1500u);
            else snprintf(text, sizeof(text), "%s", line);
            int w = fb_text_width_aa(text, base);
            if (w > FB_WIDTH - 28) {
                printf("[-] learn page %s: \"%s\" is %d px (%d px fit)\n",
                       remote_lang_code((remote_lang_t)lang), text, w, FB_WIDTH - 28);
                s_fail = 1;
            }
        }
    }
    g_current_view = VIEW_SETTINGS;
    g_settings_subview = SETTINGS_VIEW_TOUCH;
    bool rows_ok = get_settings_sub_count() == 6;
    if (keys_fit && rows_ok) {
        printf("[+] Navigation keys: no switch on the TOUCH page, the Select key prompt fits in every language\n");
    } else {
        printf("[-] Navigation keys: prompt fits %d, TOUCH page rows %d\n", keys_fit, get_settings_sub_count());
        s_fail = 1;
    }

    /* 5. The Restart remote page follows the power source */
    check_restart_page();

    /* 6. Breadcrumbs */
    check_breadcrumbs();

    if (s_fail) {
        printf("[-] test_remote_settings_screens: FAILED\n");
        return 1;
    }
    printf("[+] test_remote_settings_screens: all checks passed\n");
    return 0;
}
