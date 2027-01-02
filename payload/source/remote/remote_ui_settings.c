#include "remote_ui.h"
#include "remote_ui_scroll.h"
#include "remote_fb.h"
#include "remote_power.h"
#include "remote_config.h"
#include "remote_rf.h"
#include "remote_ir.h"
#include "harmony_version.h"
#include "remote_plugin_app.h"
#include "remote_radio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/reboot.h>

/* Only the palette and labels are kept here. Moving focus never loads
 * theme assets, changes the schedule or writes a preference. */
static theme_preview_t *s_previews;
static int s_preview_count, s_picker_row;

static const char *picker_current(void) {
    return s_picker_row == SETTINGS_DAY ? g_theme_day :
           s_picker_row == SETTINGS_NIGHT ? g_theme_night : g_theme_manual;
}

void settings_open_theme_picker(int row) {
    theme_preview_t *previews;
    int count = theme_list_previews(&previews);
    if (!count) return;
    pthread_mutex_lock(&g_render_mutex);
    free(s_previews);
    s_previews = previews;
    s_preview_count = count;
    s_picker_row = row;
    g_selected_sub_item = 0;
    for (int i = 0; i < count; ++i)
        if (!strcmp(previews[i].name, picker_current())) g_selected_sub_item = i;
    g_settings_subview = SETTINGS_VIEW_THEME_PICKER;
    pthread_mutex_unlock(&g_render_mutex);
}

int settings_theme_picker_row(void) { return s_picker_row; }

const char *settings_theme_choice(int idx) {
    return idx >= 0 && idx < s_preview_count ? s_previews[idx].name : NULL;
}

int settings_category_count(void) {
    return remote_plugin_app_count() > 0 ? SETTINGS_CATEGORY_MAX : SETTINGS_CATEGORY_APPS;
}

int settings_item_count(settings_subview_t page) {
    switch (page) {
        case SETTINGS_VIEW_CATEGORIES: return settings_category_count();
        case SETTINGS_VIEW_ACTIVITIES: return app_page_name() ? 8 : 7;
        case SETTINGS_VIEW_HOME_LAYOUT: return SETTINGS_HOME_COUNT;
        case SETTINGS_VIEW_HOME_STYLE: return HOME_LAYOUT_COUNT;
        case SETTINGS_VIEW_HOME_GRID: return UI_GRID_CHOICES;
        case SETTINGS_VIEW_ACTIVITY_GRID: return UI_GRID_CHOICES + 1;
        case SETTINGS_VIEW_ROW_HEIGHT: return ROW_SIZE_COUNT;
        case SETTINGS_VIEW_TEXT_SIZE: return 2;
        case SETTINGS_VIEW_DISPLAY:    return SETTINGS_DISPLAY_COUNT;
        case SETTINGS_VIEW_THEME_SCHEDULE: return SETTINGS_THEME_COUNT;
        case SETTINGS_VIEW_THEME_PICKER: return s_preview_count;
        case SETTINGS_VIEW_TOUCH:      return 6;
        case SETTINGS_VIEW_POWER:      return SETTINGS_POWER_COUNT;
        case SETTINGS_VIEW_SYSTEM:     return SETTINGS_SYSTEM_COUNT;
        case SETTINGS_VIEW_UPDATE:     return 2;
        case SETTINGS_VIEW_FACTORY_RESET: return 2;
        case SETTINGS_VIEW_REBOOT:        return 2;
        case SETTINGS_VIEW_SUSPEND:       return 2;
        case SETTINGS_VIEW_IR_LEARN:      return ui_ir_learn_button_count();
        case SETTINGS_VIEW_RADIO:         return 2;
        default: return 0;
    }
}

int get_settings_sub_count(void) {
    return settings_item_count(g_settings_subview);
}

/* Row geometry of the Settings pages, used by the drawing and by settings_item_at() */
#define SETTINGS_CAT_Y         UI_CONTENT_Y
#define SETTINGS_CAT_H         43
#define SETTINGS_CAT_GAP       3

/* Six rows fill the page; a seventh (Apps, while apps are installed) makes them shorter, so
 * every row stays on screen without scrolling (a row too short for its description drops it) */
static int settings_cat_h(int n) {
    int h = (settings_bottom() - SETTINGS_CAT_Y - (n - 1) * SETTINGS_CAT_GAP) / n;
    return h < SETTINGS_CAT_H ? h : SETTINGS_CAT_H;
}
#define SETTINGS_UPDATE_INFO_Y (settings_top() + 5)
#define SETTINGS_UPDATE_INFO_H 36

/* Five to eight whole rows. Leave one pixel between neighbours and a little
 * more at the group boundaries. Theme has three pairs (choice, colours, times). */
#define SETTINGS_GROUP_GAP 6
#define LAYOUT_GROUP_HEADING 17
#define LAYOUT_MARGIN 6
#define LAYOUT_GAP 4

/* The grid sizes as rows with their names, where the other themes show a diagram of each */
static bool grid_rows(settings_subview_t page) {
    return g_theme.menus == MENUS_ROWS && (page == SETTINGS_VIEW_HOME_GRID || page == SETTINGS_VIEW_ACTIVITY_GRID);
}

static int settings_group(settings_subview_t page, int i) {
    if (page == SETTINGS_VIEW_HOME_LAYOUT) return g_theme.menus != MENUS_ROWS && i >= SETTINGS_ACTIVITY_GRID;
    if (grid_rows(page)) return 0;
    if (page == SETTINGS_VIEW_DISPLAY || page == SETTINGS_VIEW_ACTIVITIES || page == SETTINGS_VIEW_THEME_SCHEDULE ||
        page == SETTINGS_VIEW_SYSTEM) return 0;
    return i / 3;
}

static int settings_list_height(settings_subview_t page, int count) {
    if (page == SETTINGS_VIEW_HOME_LAYOUT && g_theme.menus != MENUS_ROWS)
        return (ui_content_bottom() - settings_top() - 8 - 2 * LAYOUT_GROUP_HEADING -
                (count - 1) * LAYOUT_GAP) / count;
    int gaps = count - 1 + settings_group(page, count - 1) * SETTINGS_GROUP_GAP;
    int h = (settings_bottom() - 5 - (settings_top() + 4) - gaps) / count;
    return page == SETTINGS_VIEW_TEXT_SIZE && h > 48 ? 48 : h; /* two rows do not fill the page */
}

static int settings_list_y(settings_subview_t page, int i, int height) {
    if (page == SETTINGS_VIEW_HOME_LAYOUT && g_theme.menus != MENUS_ROWS)
        return settings_top() + 4 + i * (height + LAYOUT_GAP) +
               (1 + settings_group(page, i)) * LAYOUT_GROUP_HEADING;
    return settings_top() + 4 + i * (height + 1) + settings_group(page, i) * SETTINGS_GROUP_GAP;
}

/* "menus": "cards". The pages keep one card height per text size and scroll when they are too long. */
#define CARD_HEADING 18
#define SETTINGS_LIST_MAX 8 /* the longest page */
#define CARD_PAD 4 /* above the first and below the last card */

static const struct { uint8_t page, item; remote_str_id_t name; } card_groups[] = {
    { SETTINGS_VIEW_ACTIVITIES, 0, STR_GROUP_REMOTE }, { SETTINGS_VIEW_ACTIVITIES, 3, STR_ACTIVITIES },
    { SETTINGS_VIEW_DISPLAY, SETTINGS_DISPLAY_BRIGHTNESS, STR_GROUP_SCREEN },
    { SETTINGS_VIEW_DISPLAY, SETTINGS_DISPLAY_KEYS, STR_BTN_BACKLIGHT },
    { SETTINGS_VIEW_DISPLAY, SETTINGS_DISPLAY_FONT, STR_GROUP_LOOK },
    { SETTINGS_VIEW_TOUCH, 0, STR_GROUP_TOUCH }, { SETTINGS_VIEW_TOUCH, 3, STR_GROUP_KEYS },
    { SETTINGS_VIEW_POWER, SETTINGS_POWER_TILT, STR_GROUP_WAKE },
    { SETTINGS_VIEW_POWER, SETTINGS_POWER_BATTERY, STR_GROUP_BATTERY },
    { SETTINGS_VIEW_SYSTEM, SETTINGS_SYSTEM_HUB, STR_GROUP_CONNECTION },
    { SETTINGS_VIEW_SYSTEM, SETTINGS_SYSTEM_IR_LEARN, STR_GROUP_TOOLS },
    { SETTINGS_VIEW_HOME_LAYOUT, SETTINGS_HOME_LAYOUT, STR_ACTIVITIES },
    { SETTINGS_VIEW_HOME_LAYOUT, SETTINGS_ACTIVITY_GRID, STR_INSIDE_ACTIVITY },
    { SETTINGS_VIEW_THEME_SCHEDULE, SETTINGS_COLOUR, STR_DISPLAY_THEME },
    { SETTINGS_VIEW_THEME_SCHEDULE, SETTINGS_AUTO, STR_GROUP_DAY_NIGHT },
    { SETTINGS_VIEW_THEME_SCHEDULE, SETTINGS_ICON_PRIORITY, STR_GROUP_ICONS },
};

static const char *card_group(settings_subview_t page, int i) {
    for (size_t k = 0; k < sizeof(card_groups) / sizeof(card_groups[0]); k++)
        if (card_groups[k].page == page && card_groups[k].item == i) return tr(card_groups[k].name);
    return NULL;
}

bool settings_scrolls(settings_subview_t page) {
    if (g_theme.menus != MENUS_CARDS) return false;
    if (page == SETTINGS_VIEW_CATEGORIES || page == SETTINGS_VIEW_HOME_STYLE || page == SETTINGS_VIEW_ROW_HEIGHT ||
        page == SETTINGS_VIEW_TEXT_SIZE) return true;
    for (size_t k = 0; k < sizeof(card_groups) / sizeof(card_groups[0]); k++)
        if (card_groups[k].page == page) return true;
    return false;
}

static int card_height(settings_subview_t page) {
    /* One pixel less lets the six categories fit at the normal size */
    return ui_card_row_h() - (page == SETTINGS_VIEW_CATEGORIES);
}

void settings_scroll_item_y(settings_subview_t page, int item, int *top, int *bottom, int *total) {
    int h = card_height(page), n = settings_item_count(page), y = CARD_PAD;
    for (int i = 0; i < n; i++) {
        int from = i ? y : 0;
        y += (card_group(page, i) ? CARD_HEADING : 0) + h;
        if (i == item) {
            if (top) *top = from;
            if (bottom) *bottom = i == n - 1 ? y + CARD_PAD : y;
        }
        if (i < n - 1) y += LAYOUT_GAP;
    }
    if (total) *total = y + CARD_PAD;
}

/* The card itself, without the heading and the space at the ends */
static int card_y(settings_subview_t page, int i, int h) {
    int bottom = 0;
    settings_scroll_item_y(page, i, NULL, &bottom, NULL);
    return bottom - h - (i == settings_item_count(page) - 1 ? CARD_PAD : 0);
}

static int settings_action_y(int i) {
    return (settings_bottom() - SETTINGS_ACTION_H - 8) - (1 - i) * (SETTINGS_ACTION_H + SETTINGS_ACTION_GAP);
}

/* Learn infrared: one to three buttons, the last at the bottom */
static int ir_learn_button_y(int i, int n) {
    return settings_action_y(i + 2 - n);
}

/* Three pairs and a full-width Classic swatch with the bundled packages.
 * Additional installed themes paginate in the same two-column grid. */
typedef struct { int x, y, w, h; } picker_rect_t;

static picker_rect_t picker_rect(int i) {
    int slot = i % SETTINGS_PICKER_PAGE;
    int pair = FB_WIDTH / 2;
    bool single = i == s_preview_count - 1 && !(slot & 1);
    bool right = ((slot & 1) != 0) != remote_lang_is_rtl();
    return (picker_rect_t){ right && !single ? pair + 4 : 8, settings_top() + 6 + (slot / 2) * 62,
                            single ? FB_WIDTH - 16 : pair - 12, 54 };
}

static picker_rect_t grid_picker_rect(settings_subview_t page, int i) {
    const int gap = LAYOUT_GAP, margin = LAYOUT_MARGIN;
    const int top = settings_top() + 4;
    int bottom = ui_content_bottom() - 5;
    bool commands = page == SETTINGS_VIEW_ACTIVITY_GRID;
    int list_h = commands ? 31 : 0, across = 3;
    int w = (FB_WIDTH - 2 * margin - (across - 1) * gap) / across;
    int h = (bottom - top - gap - (list_h ? list_h + gap : 0)) / 2;
    if (commands && i == UI_GRID_CHOICES) return (picker_rect_t){margin, bottom - list_h, FB_WIDTH - 2 * margin, list_h};
    int column = remote_lang_is_rtl() ? across - 1 - i % across : i % across;
    return (picker_rect_t){margin + column * (w + gap), top + (i / across) * (h + gap), w, h};
}

int settings_item_at(int x, int y) {
    int n = get_settings_sub_count();
    if (!n) return -1;
    if (settings_scrolls(g_settings_subview)) {
        int top = settings_top(), h = card_height(g_settings_subview);
        if (x < LAYOUT_MARGIN || x >= FB_WIDTH - LAYOUT_MARGIN || y < top || y >= settings_bottom()) return -1;
        y += list_scroll_offset() - top;
        for (int i = 0; i < n; i++) {
            int card = card_y(g_settings_subview, i, h);
            if (y >= card && y < card + h) return i;
        }
        return -1;
    }
    if (g_settings_subview == SETTINGS_VIEW_HOME_LAYOUT && g_theme.menus != MENUS_ROWS &&
        (x < LAYOUT_MARGIN || x >= FB_WIDTH - LAYOUT_MARGIN)) return -1;
    if ((g_settings_subview == SETTINGS_VIEW_HOME_GRID || g_settings_subview == SETTINGS_VIEW_ACTIVITY_GRID) &&
        !grid_rows(g_settings_subview)) {
        for (int i = 0; i < n; i++) {
            picker_rect_t r = grid_picker_rect(g_settings_subview, i);
            if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) return i;
        }
        return -1;
    }
    if (g_settings_subview == SETTINGS_VIEW_THEME_PICKER) {
        int first = g_selected_sub_item / SETTINGS_PICKER_PAGE * SETTINGS_PICKER_PAGE;
        for (int i = first; i < n && i < first + SETTINGS_PICKER_PAGE; i++) {
            picker_rect_t r = picker_rect(i);
            if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) return i;
        }
        return -1;
    }
    if (g_settings_subview == SETTINGS_VIEW_IR_LEARN) {
        for (int i = 0; i < n; i++) {
            int top = ir_learn_button_y(i, n);
            if (y >= top && y < top + SETTINGS_ACTION_H) return i;
        }
        return -1;
    }
    bool categories = g_settings_subview == SETTINGS_VIEW_CATEGORIES;
    bool actions = g_settings_subview == SETTINGS_VIEW_UPDATE || g_settings_subview == SETTINGS_VIEW_FACTORY_RESET ||
                   g_settings_subview == SETTINGS_VIEW_REBOOT || g_settings_subview == SETTINGS_VIEW_SUSPEND;
    int h = categories ? settings_cat_h(n) : actions ? SETTINGS_ACTION_H : settings_list_height(g_settings_subview, n);
    for (int i = 0; i < n; i++) {
        int top = categories ? SETTINGS_CAT_Y + i * (h + SETTINGS_CAT_GAP) :
                  actions ? settings_action_y(i) : settings_list_y(g_settings_subview, i, h);
        if (y >= top && y < top + h) return i;
    }
    return -1;
}

/* A thin selection edge leaves the full width for names and values.
 * The row rectangle is also the tap target, including for physical navigation. */
static void setting_row(int y, int h, bool lit, bool last) {
    bool down = ui_pressed(0, y, FB_WIDTH, h);
    ui_row(8, y, FB_WIDTH - 16, h, lit, down, !last);
}

/* A row is lit by the keys' or swipes' focus while it shows, else with Breadcrumbs
 * when it is the row last chosen on its page. A touch hides the focus, not the trail. */
static bool settings_row_lit(settings_subview_t page, int i, bool selected) {
    if (ui_local_focus()) return selected;
    return g_breadcrumbs && i == settings_crumb(page);
}

/* Theme symbols describe the setting (language, order, haptics, etc.).
 * Older themes retain the corresponding stock glyph. */
typedef struct { const char *symbol, *stock; } setting_icon_t;

static bool setting_icon(int x, int y, int size, setting_icon_t icon) {
    char path[128];
    if (icon.symbol && g_theme.dir[0]) {
        snprintf(path, sizeof(path), "%s/%s.png", g_theme.dir, icon.symbol);
        if (blit_png_file(x, y, size, size, path)) return true;
    }
    if (!icon.stock) return false;
    snprintf(path, sizeof(path), "/opt/luadraws/appscommon/asset/%s.png", icon.stock);
    return blit_png_file(x, y, size, size, path);
}

static void render_cards(settings_subview_t page, int selected, int current, const char *const *names, const char *const *values,
                         const uint16_t *tones, const setting_icon_t *icons, const bool *arrows);

void render_settings_categories(void) {
    int n = settings_category_count();
    int card_h = settings_cat_h(n);
    if (g_selected_category >= n) g_selected_category = n - 1; /* the last app was removed */

    const char *cat_names[SETTINGS_CATEGORY_MAX] = {
        tr(STR_CAT_CONFIG),
        tr(STR_CAT_DISPLAY),
        tr(STR_CAT_TOUCH),
        tr(STR_CAT_POWER),
        tr(STR_CAT_SYSTEM),
        tr(STR_CAT_UPDATE),
        tr(STR_APPS)
    };
    const char *cat_descs[SETTINGS_CATEGORY_MAX] = {
        tr(STR_CAT_CONFIG_DESC),
        tr(STR_CAT_DISPLAY_DESC),
        tr(STR_CAT_TOUCH_DESC),
        tr(STR_CAT_POWER_DESC),
        tr(STR_CAT_SYSTEM_DESC),
        tr(STR_CAT_UPDATE_DESC),
        tr(STR_CAT_APPS_DESC)
    };
    static const setting_icon_t cat_icons[SETTINGS_CATEGORY_MAX] = {
        { "settings/preferences", "footer/devices" },
        { NULL, "hue/brightness" },
        { "settings/touch", "gesture/gesturehand" },
        { NULL, "footer/flip" },
        { "settings/hub", "pairing/connectHub" },
        { "settings/download", "footer/footermenu_sleeptimer" },
        { "settings/apps", NULL },
    };

    static const char *const art[SETTINGS_CATEGORY_MAX] = {
        "categories/preferences", "categories/display", "categories/controls",
        "categories/power", "categories/system", "categories/updates", "categories/apps"
    };
    bool rtl = remote_lang_is_rtl();
    bool ota = g_update_ota_available && harmony_version_compare(g_hub_ota_version, HARMONY_REMOTE_VERSION) > 0;
    if (g_theme.menus == MENUS_CARDS) {
        uint16_t tones[SETTINGS_CATEGORY_MAX];
        bool arrows[SETTINGS_CATEGORY_MAX];
        for (int i = 0; i < n; i++) {
            tones[i] = RGB_TEXT_MUTED;
            arrows[i] = true;
        }
        if (g_update_config_available) {
            cat_descs[0] = tr(STR_DETAIL_FORMAT_SYNC);
            tones[0] = RGB_TEAL;
        }
        if (ota) {
            cat_descs[5] = tr(STR_DETAIL_FORMAT_UPDATE);
            tones[5] = RGB_YELLOW;
        }
        render_cards(SETTINGS_VIEW_CATEGORIES, g_selected_category, -1, cat_names, cat_descs, tones, cat_icons, arrows);
        return;
    }
    for (int i = 0; i < n; i++) {
        int y = SETTINGS_CAT_Y + i * (card_h + SETTINGS_CAT_GAP);
        setting_row(y, card_h, settings_row_lit(SETTINGS_VIEW_CATEGORIES, i, i == g_selected_category),
                    i == n - 1 || g_theme.glass_controls);
        bool large = g_theme.glass_controls &&
                     setting_icon(rtl ? FB_WIDTH - 40 : 12, y + (card_h - 28)/2, 28,
                                  (setting_icon_t){art[i], NULL});
        bool has_icon = large || setting_icon(rtl ? FB_WIDTH - 36 : 16, y + (card_h - 20)/2, 20, cat_icons[i]);
        if (!has_icon && i == SETTINGS_CATEGORY_APPS) { /* four tiles, as the menu's Apps row */
            int x0 = rtl ? FB_WIDTH - 36 : 16, y0 = y + (card_h - 18) / 2;
            for (int t = 0; t < 4; t++) fb_fill_rect(x0 + (t % 2) * 10, y0 + (t / 2) * 10, 8, 8, RGB_WHITE);
            has_icon = true;
        }
        int inset = large ? 51 : has_icon ? 47 : 16;
        if (g_theme.glass_controls && i < n - 1)
            fb_fill_rect(rtl ? 12 : inset, y + card_h + 1, FB_WIDTH - inset - 12, 1, RGB_DIVIDER);
        const char *badge = i == 5 && ota ? tr(STR_DETAIL_FORMAT_UPDATE) :
                            i == 0 && g_update_config_available ? tr(STR_DETAIL_FORMAT_SYNC) : NULL;
        const font_aa_t *small = g_theme.font_main_base;
        int end = 29;
        if (badge) {
            int bw = fb_text_width_aa(badge, small);
            fb_draw_text_aa(rtl ? 14 : FB_WIDTH - 14 - bw, y + (card_h - small->height)/2,
                            badge, i == 5 ? RGB_YELLOW : RGB_TEAL, small);
            end = 19 + bw;
        } else fb_chevron(rtl ? 18 : FB_WIDTH - 19, y + card_h/2, rtl, RGB_TEXT_MUTED);
        int width = FB_WIDTH - end - inset;
        const font_aa_t *title = &g_font_title;
        if (fb_text_width_aa(cat_names[i], title) > width) title = &g_font_main;
        bool describe = title->height + small->height <= card_h - 2 &&
                        fb_text_width_aa(cat_descs[i], small) <= width;
        int top = y + (card_h - title->height - (describe ? small->height : 0)) / 2;
        char fit[96];
        fb_fit_text_aa(fit, sizeof(fit), cat_names[i], title, width);
        fb_draw_text_aa(rtl ? FB_WIDTH - inset - fb_text_width_aa(fit, title) : inset, top,
                        fit, RGB_WHITE, title);
        if (describe)
            fb_draw_text_aa(rtl ? FB_WIDTH - inset - fb_text_width_aa(cat_descs[i], small) : inset,
                            top + title->height, cat_descs[i], RGB_TEXT_MUTED, small);
    }
}

static void setting_heading(const char *text) {
    if (g_theme.title_left) ui_header_title(text);
    else ui_back_heading(text, FB_WIDTH);
}

static const char *const grid_sizes[] = {
    NULL, "1 × 2", "1 × 3", "2 × 3", "3 × 5", "1 × 1", "2 × 2", "2 × 4",
    "1 × 4", "1 × 5", "2 × 1", "2 × 5", "3 × 1", "3 × 2", "3 × 3", "3 × 4"
};

static const remote_str_id_t grid_captions[] = {
    STR_GRID_LARGE_LABELS, STR_GRID_SIDE_LABEL, STR_GRID_BELOW_LABEL, STR_GRID_ICONS_ONLY
};
static const char *grid_caption(int grid, bool home) {
    /* 2 x 4 draws like 2 x 3. 2 x 5 is too low for that, but the home keeps its label below the
     * icon unless the theme places its tiles. */
    bool side = !home || theme_grid_tile(2, 5);
    return tr(grid == RF_GRID_2X4 || (grid == RF_GRID_2X5 && !side) ? STR_GRID_BELOW_LABEL :
              grid == RF_GRID_2X5 ? STR_GRID_SIDE_LABEL :
              grid_captions[grid - RF_GRID_1X2]);
}

static const remote_str_id_t home_styles[] = {
    STR_HOME_STYLE_THEME_DEFAULT, STR_DETAIL_LIST, STR_HOME_STYLE_GRAPHIC_TILES, STR_DETAIL_CAROUSEL
};

static void draw_card(picker_rect_t r, bool selected, bool down) {
    ui_card(r.x, r.y, r.w, r.h, selected, down);
}

static void layout_card(picker_rect_t r, bool selected) {
    draw_card(r, selected, ui_pressed(r.x, r.y, r.w, r.h));
}

/* A group's name, in spaced capitals under "header": "title_left". Hebrew has no capitals and
 * keeps its own spacing. */
static void layout_group(int x, int y, int w, int h, const char *text, const font_aa_t *font) {
    if (!g_theme.title_left) {
        ui_label(x, y, w, h, text, font, RGB_TEAL, false);
        return;
    }
    char caps[96];
    snprintf(caps, sizeof(caps), "%s", text);
    int letters = 0;
    for (unsigned char *p = (unsigned char *)caps; *p; p++) {
        if (*p >= 'a' && *p <= 'z') *p -= 'a' - 'A';
        else if (*p == 0xc3 && p[1] >= 0xa0 && p[1] <= 0xbe && p[1] != 0xb7) p[1] -= 0x20; /* à to þ */
        if ((*p & 0xc0) != 0x80) letters++;
    }
    if (remote_lang_is_rtl() || fb_text_width_aa(caps, font) + letters > w) {
        ui_label(x, y, w, h, caps, font, RGB_TEAL, false);
        return;
    }
    y += (h - font->height) / 2;
    for (const char *p = caps; *p;) {
        char letter[5] = { *p++ };
        for (int n = 1; n < 4 && ((unsigned char)*p & 0xc0) == 0x80; n++) letter[n] = *p++;
        fb_draw_text_aa(x, y, letter, RGB_TEAL, font);
        x += fb_text_width_aa(letter, font) + 1;
    }
}

/* values, icons and arrows may be NULL. current: the choice in use on a page of choices, else -1 */
static void render_cards(settings_subview_t page, int selected, int current, const char *const *names, const char *const *values,
                         const uint16_t *tones, const setting_icon_t *icons, const bool *arrows) {
    list_geom_t g;
    const int top = settings_top(), bottom = settings_bottom();
    const int scroll = list_settings_offset(page, selected, &g), h = card_height(page);
    const int icon_size = page == SETTINGS_VIEW_HOME_LAYOUT ? 22 : 20;
    const font_aa_t *name_font = theme_card_name_font(), *value_font = theme_card_value_font();
    const font_aa_t *small = g_theme.font_main_base ? g_theme.font_main_base : &g_font_main;
    const bool rtl = remote_lang_is_rtl();
    fb_clip_rows(top, bottom);
    for (int i = 0; i < g.count; i++) {
        picker_rect_t r = { LAYOUT_MARGIN, top + card_y(page, i, h) - scroll, FB_WIDTH - 2 * LAYOUT_MARGIN, h };
        const char *group = card_group(page, i);
        if (r.y + r.h <= top || r.y - (group ? CARD_HEADING : 0) >= bottom) continue;
        if (group) layout_group(r.x + 4, r.y - CARD_HEADING, r.w - 8, CARD_HEADING, group, small);
        /* Only the part on screen takes a touch */
        int from = r.y < top ? top : r.y, to = r.y + r.h > bottom ? bottom : r.y + r.h;
        draw_card(r, i == current || settings_row_lit(page, i, i == selected), from < to && ui_pressed(r.x, from, r.w, to - from));
        bool icon = icons && setting_icon(rtl ? r.x + r.w - 10 - icon_size : r.x + 10, r.y + (h - icon_size) / 2, icon_size, icons[i]);
        int inset = icon ? 41 : 10, end = arrows && arrows[i] ? 23 : 10;
        if (arrows && arrows[i]) fb_chevron(rtl ? r.x + 12 : r.x + r.w - 12, r.y + h / 2, rtl, RGB_TEAL);
        int x = r.x + (rtl ? end : inset), w = r.w - inset - end;
        const font_aa_t *nf = name_font, *vf = value_font;
        if (fb_text_width_aa(names[i], nf) > w) nf = small;
        const char *note = values ? values[i] : "";
        if (fb_text_width_aa(note, vf) > w) vf = small;
        /* A description that is still too long goes; a setting's value is cut */
        bool value = note[0] && (page != SETTINGS_VIEW_CATEGORIES || fb_text_width_aa(note, vf) <= w);
        int y = r.y + (h - nf->height - (value ? vf->height + 1 : 0)) / 2;
        char fit[96];
        ui_label(x, y, w, nf->height, fb_fit_text_aa(fit, sizeof(fit), names[i], nf, w), nf, RGB_WHITE, false);
        if (value) ui_label(x, y + nf->height + 1, w, vf->height, fb_fit_text_aa(fit, sizeof(fit), note, vf, w), vf, tones[i], false);
    }
    fb_clip_reset();
    render_scroll_thumb(&g, scroll);
}

/* A page of choices as rows, the current one lit */
static void render_choice_rows(settings_subview_t page, int count, int current, int selected,
                               const char *const *names, const char *const *notes) {
    int h = settings_list_height(page, count);
    const font_aa_t *small = g_theme.font_main_base ? g_theme.font_main_base : &g_font_main;
    bool rtl = remote_lang_is_rtl();
    for (int i = 0; i < count; i++) {
        int y = settings_list_y(page, i, h);
        ui_row(8, y, FB_WIDTH - 16, h, i == current || (ui_key_focus() && i == selected),
               ui_pressed(0, y, FB_WIDTH, h), i < count - 1);
        int note = notes && notes[i] ? fb_text_width_aa(notes[i], small) : 0;
        if (note) ui_label_side(14, y, FB_WIDTH - 28, h, notes[i], small, RGB_TEXT_MUTED, !rtl);
        int w = FB_WIDTH - 28 - (note ? note + 9 : 0);
        ui_label(rtl ? FB_WIDTH - 14 - w : 14, y, w, h, names[i], &g_font_main, i == current ? RGB_TEAL : RGB_WHITE, false);
    }
}

/* These are readouts of the same full-width tap targets. Only a genuine
 * two-state preference gets a switch. Timeouts, Night mode, haptic length
 * and other cycling values keep their labels. */
typedef enum { VALUE, SWITCH_OFF, SWITCH_ON, BRIGHTNESS, SUBPAGE } setting_control_t;
static void render_settings_items(settings_subview_t page, int selected, const char *title,
                                  int count, const char **labels,
                                  const char values[][32], const uint16_t *val_colors,
                                  const setting_icon_t *icons, const setting_control_t *controls);

static void render_layout(int selected) {
    static const remote_str_id_t labels[] = {
        STR_HOME_SCREEN_STYLE, STR_GRID_SIZE, STR_ACTIVITY_BUTTON_LAYOUT, STR_ROW_SIZE, STR_SHOW_FOOTER
    };
    static const remote_str_id_t heights[] = { STR_FONT_NORMAL, STR_FONT_LARGE, STR_FONT_XLARGE };
    static const setting_icon_t icons[] = {
        { "controls/home", "footer/wiihome" },
        { "settings/keypad", "footer/devices" },
        { "settings/softkeys", "footer/devices" },
        { "settings/preferences", "footer/settings" },
        { NULL, "footer/menu" }
    };
    static const char *const row_art[] = {
        "settings/layout_home", "settings/layout_grid", "settings/layout_buttons",
        "settings/layout_rows", "settings/layout_footer"
    };
    char home_grid[96], buttons_value[96], row_height[96];
    snprintf(home_grid, sizeof(home_grid), "%s", g_home_grid ? grid_sizes[g_home_grid] : tr(STR_DETAIL_THEME));
    if (activity_grid_known(g_home_grid) && g_home_grid)
        snprintf(home_grid, sizeof(home_grid), "%s · %s",
                 grid_sizes[g_home_grid], grid_caption(g_home_grid, true));
    snprintf(buttons_value, sizeof(buttons_value), "%s", tr(STR_DETAIL_LIST));
    if (activity_grid())
        snprintf(buttons_value, sizeof(buttons_value), "%s · %s",
                 tr(STR_HOME_STYLE_GRAPHIC_TILES), grid_sizes[activity_grid()]);
    snprintf(row_height, sizeof(row_height), "%s · %s", tr(STR_DETAIL_LIST), tr(heights[g_row_size]));
    const char *const values[] = {
        tr(home_styles[g_home_layout]),
        home_grid, buttons_value, row_height,
        tr(g_home_footer == RF_FOOTER_THEME ? STR_DETAIL_THEME :
           g_home_footer == RF_FOOTER_SHOW ? STR_DETAIL_ON : STR_DETAIL_OFF)
    };
    if (g_theme.menus != MENUS_DEFAULT) {
        const char *names[SETTINGS_HOME_COUNT];
        char shorter[SETTINGS_HOME_COUNT][32];
        setting_icon_t card_icons[SETTINGS_HOME_COUNT];
        uint16_t tones[SETTINGS_HOME_COUNT];
        for (int i = 0; i < SETTINGS_HOME_COUNT; i++) {
            names[i] = tr(labels[i]);
            tones[i] = RGB_TEXT_MUTED;
            card_icons[i] = icons[i];
            char path[128], real[256];
            snprintf(path, sizeof(path), "%s/%s.png", g_theme.dir, row_art[i]);
            if (g_theme.dir[0] && access(remote_fs_path(path, real, sizeof(real)), R_OK) == 0)
                card_icons[i].symbol = row_art[i];
            snprintf(shorter[i], sizeof(shorter[i]), "%s", i == SETTINGS_HOME_GRID && g_home_grid ? grid_sizes[g_home_grid] :
                     i == SETTINGS_ACTIVITY_GRID && activity_grid() ? grid_sizes[activity_grid()] :
                     i == SETTINGS_ROW_HEIGHT ? tr(heights[g_row_size]) : values[i]);
        }
        if (g_theme.menus == MENUS_CARDS) {
            static const bool arrows[SETTINGS_HOME_COUNT] = { true, true, true, true, false };
            setting_heading(tr(STR_HOME_LAYOUT));
            render_cards(SETTINGS_VIEW_HOME_LAYOUT, selected, -1, names, values, tones, card_icons, arrows);
        } else {
            static const setting_control_t controls[SETTINGS_HOME_COUNT] = { SUBPAGE, SUBPAGE, SUBPAGE, SUBPAGE, VALUE };
            render_settings_items(SETTINGS_VIEW_HOME_LAYOUT, selected, tr(STR_HOME_LAYOUT), SETTINGS_HOME_COUNT,
                                  names, shorter, NULL, card_icons, controls);
        }
        return;
    }
    const font_aa_t *small = g_theme.font_main_base ? g_theme.font_main_base : &g_font_main;
    bool rtl = remote_lang_is_rtl();
    picker_rect_t r = {
        .x = LAYOUT_MARGIN,
        .w = FB_WIDTH - 2 * LAYOUT_MARGIN,
        .h = settings_list_height(SETTINGS_VIEW_HOME_LAYOUT, SETTINGS_HOME_COUNT)
    };
    setting_heading(tr(STR_HOME_LAYOUT));
    for (int i = 0; i < SETTINGS_HOME_COUNT; i++) {
        r.y = settings_list_y(SETTINGS_VIEW_HOME_LAYOUT, i, r.h);
        if (i == SETTINGS_HOME_LAYOUT || i == SETTINGS_ACTIVITY_GRID) {
            const char *group = tr(i == SETTINGS_HOME_LAYOUT ? STR_ACTIVITIES : STR_INSIDE_ACTIVITY);
            layout_group(r.x + 4, r.y - LAYOUT_GROUP_HEADING, r.w - 8, LAYOUT_GROUP_HEADING, group, small);
        }
        layout_card(r, i == selected && ui_local_focus());
        /* A theme can draw these rows with its own symbols, a little larger than the shared ones */
        bool art = setting_icon(rtl ? r.x + r.w - 32 : r.x + 10, r.y + (r.h - 22) / 2, 22,
                                (setting_icon_t){ row_art[i], NULL });
        bool icon = art || setting_icon(rtl ? r.x + r.w - 30 : r.x + 10,
                                        r.y + (r.h - 20) / 2, 20, icons[i]);
        int inset = art ? 41 : icon ? 39 : 10;
        int end = i == SETTINGS_HOME_FOOTER ? 10 : 23;
        if (i != SETTINGS_HOME_FOOTER)
            fb_chevron(rtl ? r.x + 12 : r.x + r.w - 12, r.y + r.h / 2, rtl, RGB_TEAL);
        /* With the title in the status bar, the name is one step larger while both lines fit */
        const font_aa_t *title = &g_font_main;
        if (g_theme.title_left && menu_font_size() == RF_FONT_NORMAL && g_theme.font_main_large) title = g_theme.font_main_large;
        if (title->height + small->height + 3 > r.h) title = &g_font_main;
        if (title->height + small->height + 3 > r.h) title = small;
        int top = r.y + (r.h - title->height - small->height - 1) / 2;
        int x = r.x + (rtl ? end : inset);
        int w = r.w - inset - end;
        ui_label(x, top, w, title->height, tr(labels[i]), title, RGB_WHITE, false);
        ui_label(x, top + title->height + 1, w, small->height, values[i], small, RGB_TEXT_MUTED, false);
    }
}

static void render_grid_picker(settings_subview_t page, int selected) {
    const bool commands = page == SETTINGS_VIEW_ACTIVITY_GRID;
    const int current = commands ? activity_grid() : g_home_grid ? g_home_grid : RF_GRID_2X3;
    setting_heading(commands ? tr(STR_ACTIVITY_BUTTON_LAYOUT) : tr(STR_GRID_SIZE));
    if (grid_rows(page)) {
        const char *names[UI_GRID_CHOICES + 1], *notes[UI_GRID_CHOICES + 1];
        int count = commands ? UI_GRID_CHOICES + 1 : UI_GRID_CHOICES, applied = -1;
        for (int i = 0; i < count; i++) {
            bool list = commands && i == UI_GRID_CHOICES;
            int grid = list ? RF_GRID_DEFAULT : ui_grid_choices[i];
            names[i] = list ? tr(STR_DETAIL_LIST) : grid_sizes[grid];
            notes[i] = list ? NULL : grid_caption(grid, !commands);
            if (grid == current) applied = i;
        }
        render_choice_rows(page, count, applied, selected, names, notes);
        return;
    }
    for (int i = 0; i < (commands ? UI_GRID_CHOICES + 1 : UI_GRID_CHOICES); ++i) {
        picker_rect_t r = grid_picker_rect(page, i);
        bool list = commands && i == UI_GRID_CHOICES;
        int grid = list ? RF_GRID_DEFAULT : ui_grid_choices[i];
        bool applied = current == grid;
        layout_card(r, applied || (ui_key_focus() && i == selected));
        if (list) {
            ui_label(r.x + 4, r.y, r.w - 8, r.h, tr(STR_DETAIL_LIST), &g_font_main, RGB_WHITE, true);
            continue;
        }
        const font_aa_t *small = g_theme.font_main_base ? g_theme.font_main_base : &g_font_main;
        int columns, rows;
        ui_grid_dims(grid, &columns, &rows);
        const char *caption = grid_caption(grid, !commands);
        int caption_h = small->height * (fb_text_width_aa(caption, small) > r.w - 6 ? 2 : 1);
        int diagram_h = r.h - g_font_main.height - caption_h - 14;
        if (diagram_h > 53) diagram_h = 53;
        if (diagram_h < 12) diagram_h = 12;
        int diagram_w = 46, gap = 2;
        int cell_w = (diagram_w - (columns - 1) * gap) / columns;
        int cell_h = (diagram_h - (rows - 1) * gap) / rows;
        int x = r.x + (r.w - columns * cell_w - (columns - 1) * gap) / 2;
        int y = r.y + (r.h - diagram_h - g_font_main.height - caption_h - 5) / 2;
        for (int row = 0; row < rows; ++row)
            for (int col = 0; col < columns; ++col)
                fb_fill_rect(x + col * (cell_w + gap), y + row * (cell_h + gap),
                             cell_w, cell_h, applied ? RGB_TEAL : RGB_TEXT_MUTED);
        y += diagram_h + 3;
        ui_label(r.x + 3, y, r.w - 6, g_font_main.height + 1,
                 grid_sizes[grid], &g_font_main, RGB_WHITE, true);
        ui_label(r.x + 3, y + g_font_main.height + 2, r.w - 6, caption_h,
                 caption, small, RGB_TEXT_MUTED, true);
    }
}

static void render_theme_picker(void) {
    remote_str_id_t heading = s_picker_row == SETTINGS_DAY ? STR_THEME_DAY :
                              s_picker_row == SETTINGS_NIGHT ? STR_THEME_NIGHT : STR_THEME_MANUAL;
    setting_heading(tr(heading));
    int first = g_selected_sub_item / SETTINGS_PICKER_PAGE * SETTINGS_PICKER_PAGE;
    for (int i = first; i < s_preview_count && i < first + SETTINGS_PICKER_PAGE; i++) {
        picker_rect_t r = picker_rect(i);
        const theme_preview_t *preview = &s_previews[i];
        const theme_palette_t *p = &preview->pal;
        bool current = !strcmp(preview->name, picker_current());
        bool down = ui_pressed(r.x, r.y, r.w, r.h);
        bool focused = ui_local_focus() && i == g_selected_sub_item;
        uint16_t bg = down ? p->card_sel : p->bg;
        fb_fill_rect(r.x, r.y, r.w, r.h, bg);
        fb_fill_rect(r.x, r.y, r.w, 17, p->status_bg);
        fb_fill_rect(r.x, r.y + 17, r.w, 1, p->divider);
        /* Sample the status bar, accent, focus and text on the real palette. */
        int x = remote_lang_is_rtl() ? r.x + r.w - 42 : r.x + 8;
        fb_round(x, r.y + 7, 17, 4, 1, p->accent, p->accent);
        fb_fill_rect(x + 21, r.y + 7, 4, 4, p->text);
        fb_fill_rect(x + 29, r.y + 7, 4, 4, p->text_muted);
        ui_label(r.x + 4, r.y + 18, r.w - 8, r.h - 18, preview->label, &g_font_title, p->text, true);
        if (current) {
            int cx = remote_lang_is_rtl() ? r.x + 13 : r.x + r.w - 14;
            for (int k = 0; k <= 8; k++) {
                if (k <= 4) fb_fill_rect(cx - 6 + k, r.y + 7 + k, 2, 2, p->accent);
                fb_fill_rect(cx - 2 + k, r.y + 11 - k, 2, 2, p->accent);
            }
        }
        fb_draw_rect(r.x, r.y, r.w, r.h, current ? p->accent : RGB_DIVIDER);
        if (down || focused) {
            fb_draw_rect(r.x - 2, r.y - 2, r.w + 4, r.h + 4, RGB_TEAL);
            fb_draw_rect(r.x - 3, r.y - 3, r.w + 6, r.h + 6, RGB_TEAL);
        }
    }
    if (s_preview_count > SETTINGS_PICKER_PAGE) {
        int pages = (s_preview_count + SETTINGS_PICKER_PAGE - 1) / SETTINGS_PICKER_PAGE;
        int page = first / SETTINGS_PICKER_PAGE;
        fb_fill_rect(FB_WIDTH - 4, settings_top() + 6 + 208 * page / (pages - 1), 2, 32, RGB_TEAL);
    }
}

static setting_control_t toggle(bool on) { return on ? SWITCH_ON : SWITCH_OFF; }

static void draw_switch(int x, int cy, bool on, bool rtl) {
    /* The I/O marks keep the state readable on a dim LCD and mirror with
     * the thumb. The whole row remains the touch target. */
    uint16_t track = on ? RGB_TEAL : fb_mix(RGB_TEXT_MUTED, RGB_CARD, 7);
    int thumb = x + (on != rtl ? 17 : 2);
    int mark = x + (on != rtl ? 8 : 23);
    fb_round(x, cy - 8, 32, 16, 3, track, track);
    fb_round(thumb, cy - 6, 13, 12, 2, RGB_CARD, RGB_HEADER);
    if (on) fb_fill_rect(mark, cy - 3, 1, 6, RGB_CARD);
    else {
        fb_round(mark - 3, cy - 3, 6, 6, 3, RGB_CARD, RGB_CARD);
        fb_round(mark - 2, cy - 2, 4, 4, 2, track, track);
    }
}

static void draw_brightness(int x, int cy, bool rtl) {
    for (int i = 0; i < 5; i++) {
        int dx = x + (rtl ? 4 - i : i) * 9;
        uint16_t ink = i < g_brightness_val ? RGB_TEAL : RGB_CARD_BORDER;
        fb_round(dx, cy - 4, 7, 8, 1, fb_mix(ink, RGB_CARD, 6), ink);
    }
}

static const char *text_size_name(int size) {
    return tr(size == MENU_FONT_XXLARGE ? STR_FONT_XXLARGE : size == RF_FONT_LARGE ? STR_FONT_LARGE : size == RF_FONT_XLARGE ? STR_FONT_XLARGE : STR_FONT_NORMAL);
}

/* Keep custom theme IDs verbatim. The built-in labels fit at the base
 * size even when the selected list size is XL. */
static void schedule_label(char out[32], const char *name) {
    /* The schedule stores IDs, including when the other theme is active.
       Capitalise the built-ins without reading theme files during a draw. */
    char label[32];
    snprintf(label, sizeof(label), "%s", name);
    if (rf_theme_id(name)) label[0] = (char)(label[0] - 'a' + 'A');
    fb_fit_text_aa(out, 32, label, g_theme.glass_controls ? g_theme.font_main_base : &g_font_main, 85);
}

static void render_settings_items(settings_subview_t page, int selected, const char *title,
                                  int count, const char **labels,
                                  const char values[][32], const uint16_t *val_colors,
                                  const setting_icon_t *icons, const setting_control_t *controls) {
    setting_heading(title);
    if (settings_scrolls(page)) {
        const char *lines[SETTINGS_LIST_MAX];
        uint16_t tones[SETTINGS_LIST_MAX];
        bool arrows[SETTINGS_LIST_MAX];
        for (int i = 0; i < count; i++) {
            lines[i] = values[i];
            /* Only a value that asks for attention has a colour */
            bool warns = val_colors && (val_colors[i] == RGB_YELLOW ||
                                        (val_colors[i] == RGB_RED && strcmp(values[i], tr(STR_DETAIL_OFF))));
            tones[i] = warns ? val_colors[i] : RGB_TEXT_MUTED;
            arrows[i] = controls && controls[i] == SUBPAGE;
        }
        render_cards(page, selected, -1, labels, lines, tones, icons, arrows);
        return;
    }
    int card_h = settings_list_height(page, count);
    bool rtl = remote_lang_is_rtl();
    bool glass = g_theme.glass_controls;

    for (int i = 0; i < count; i++) {
        int y = settings_list_y(page, i, card_h);
        int cy = y + card_h / 2;
        if (i && settings_group(page, i) != settings_group(page, i - 1)) {
            fb_fill_rect(14, y - SETTINGS_GROUP_GAP / 2 - 1, FB_WIDTH - 28, 1, RGB_DIVIDER);
        }
        setting_row(y, card_h, settings_row_lit(page, i, i == selected), true);
        bool icon = icons && setting_icon(rtl ? FB_WIDTH - 34 : 14, y + (card_h - 20)/2, 20, icons[i]);
        int inset = icon ? (glass ? 42 : 38) : 14;
        int end = 14;
        setting_control_t control = controls ? controls[i] : VALUE;
        if (!glass && control != SUBPAGE) control = VALUE;
        if (control == SUBPAGE) {
            fb_chevron(rtl ? 15 : FB_WIDTH - 16, cy, rtl, RGB_TEXT_MUTED);
            end += 14;
        }
        int room = FB_WIDTH - inset - end;
        const char *value = values[i];
        const font_aa_t *vf = &g_font_main;
        const font_aa_t *lf = &g_font_main;
        int vw = 0;
        const int gutter = 9;
        if (control == SWITCH_ON || control == SWITCH_OFF) {
            vw = 32;
            draw_switch(rtl ? end : FB_WIDTH - end - vw, cy, control == SWITCH_ON, rtl);
        } else if (control == BRIGHTNESS) {
            vw = 43;
            draw_brightness(rtl ? end : FB_WIDTH - end - vw, cy, rtl);
        } else if (value[0]) {
            /* Step down together for a long translation before shrinking just
             * the value. Keep the label on one line whenever it fits. */
            const font_aa_t *medium = g_theme.font_main_large;
            if (medium && medium->height < lf->height &&
                fb_text_width_aa(labels[i], lf) + gutter + fb_text_width_aa(value, vf) > room)
                lf = vf = medium;
            if (fb_text_width_aa(labels[i], lf) + gutter + fb_text_width_aa(value, vf) > room)
                vf = g_theme.font_main_base;
            char fit[96];
            fb_fit_text_aa(fit, sizeof(fit), value, vf, room - 46);
            vw = fb_text_width_aa(fit, vf);
            uint16_t tone = val_colors ? val_colors[i] : RGB_TEAL;
            if (tone == RGB_GREEN) tone = RGB_TEAL;
            if (tone == RGB_RED && !strcmp(value, tr(STR_DETAIL_OFF))) tone = RGB_TEXT_MUTED;
            fb_draw_text_aa(rtl ? end : FB_WIDTH - end - vw, y + (card_h - vf->height)/2, fit, tone, vf);
        }
        int width = room - (vw ? vw + gutter : 0);
        if (fb_text_width_aa(labels[i], lf) > width) lf = g_theme.font_main_base;
        ui_label(rtl ? FB_WIDTH - inset - width : inset, y + 2, width, card_h - 4,
                 labels[i], lf, RGB_WHITE, false);
    }
}

static void setting_action(int y, int h, int i) {
    if (card_menus()) {
        ui_key(CARD_X, y, CARD_W, h, i == g_selected_sub_item && ui_local_focus(), ui_pressed(0, y, FB_WIDTH, h));
        return;
    }
    if (g_theme.glass_controls) {
        ui_key(8, y, FB_WIDTH - 16, h, i == g_selected_sub_item && ui_local_focus(),
               ui_pressed(0, y, FB_WIDTH, h));
    } else setting_row(y, h, i == g_selected_sub_item && ui_local_focus(), i == 1);
}

/* Keep a warning to four short lines. Use the largest face that fits the
 * entire message, so changing the text size cannot hide a consequence. */
static void settings_message(const char *title, const char *a, const char *b,
                             const char *c, const char *d, uint16_t tone) {
    int top = settings_top() + 7;
    if (g_theme.title_left && !ui_header_title_fits(title)) {
        /* A warning's title is never cut: it goes above the lines, under the parent page's name */
        const char *parent = tr(g_settings_subview == SETTINGS_VIEW_SUSPEND ? STR_CAT_POWER : STR_CAT_SYSTEM);
        if (ui_header_title_fits(parent)) setting_heading(parent);
        const font_aa_t *face = g_theme.font_title_base;
        if (!face || fb_text_width_aa(title, face) > FB_WIDTH - 28) face = g_theme.font_main_base;
        ui_label(14, top - 2, FB_WIDTH - 28, face->height, title, face, RGB_TEAL, false);
        top += 19;
    } else setting_heading(title);
    const char *lines[] = {a, b, c, d};
    const font_aa_t *font = &g_font_main;
    for (int i = 0; i < 4; i++)
        if (fb_text_width_aa(lines[i], font) > FB_WIDTH - 28 || font->height > 23)
            font = g_theme.font_main_base;
    for (int i = 0; i < 4; i++) {
        int y = top + i * 26 + (26 - font->height) / 2 + (i >= 2 ? 12 : 0);
        ui_label(14, y, FB_WIDTH - 28, font->height, lines[i], font, i < 2 ? RGB_WHITE : tone, false);
    }
}

static void settings_decision(const char *accept, uint16_t color) {
    for (int i = 0; i < 2; i++) {
        int y = settings_action_y(i);
        setting_action(y, SETTINGS_ACTION_H, i);
        ui_label(14, y, FB_WIDTH - 28, SETTINGS_ACTION_H, i ? accept : tr(STR_CANCEL),
                 &g_font_title, i ? color : RGB_WHITE, true);
    }
}

static void render_settings_factory_reset(void) {
    if (g_factory_reset_stage == 0) {
        settings_message(tr(STR_DETAIL_REVERT_TO_STOCK_FIRMWARE),
                         tr(STR_DETAIL_REMOVES_CUSTOM_SOFTWARE), tr(STR_DETAIL_AND_RESTORES_OFFICIAL_LOGITECH_UI),
                         tr(STR_DETAIL_DELETES_SETTINGS_HUB_NAMES), tr(STR_DETAIL_LOGS_AND_SSH_KEYS), RGB_YELLOW);
        settings_decision(tr(STR_PROCEED_TO_RESET), RGB_YELLOW);
    } else {
        settings_message(tr(STR_DETAIL_ARE_YOU_ABSOLUTELY_SURE),
                         tr(STR_DETAIL_REMOTE_WILL_RESTORE_STOCK_STARTUP), tr(STR_DETAIL_SYNC_FLASH_AND_REBOOT_TO_LOGITECH),
                         tr(STR_DETAIL_THE_RF_PAIRING_IS_KEPT), tr(STR_DETAIL_DEVICE_REBOOTS_IMMEDIATELY), RGB_YELLOW);
        settings_decision(tr(STR_YES_RESET_REMOTE), RGB_RED);
    }
}

static void render_settings_reboot(void) {
    settings_message(tr(STR_REBOOT_REMOTE), tr(STR_DETAIL_RESTART_REMOTE_CLEANLY),
                     tr(STR_DETAIL_SAVED_CONFIGS_AND_PAIRED_HUB), tr(STR_DETAIL_CONNECTION_WILL_BE_RESTORED),
                     tr(remote_on_external_power() ? STR_DETAIL_DEVICE_REBOOTS_IN_A_FEW_SECONDS
                                                   : STR_DETAIL_BATTERY_NO_FULL_RESTART), RGB_TEXT_MUTED);
    settings_decision(tr(STR_REBOOT_REMOTE_NOW), RGB_TEAL);
}

static void render_settings_radio(void) {
    bool fast = remote_radio_is_fast();
    settings_message(tr(STR_RADIO_SPEED), tr(fast ? STR_RADIO_IS_ON : STR_RADIO_GAIN),
                     tr(fast ? STR_RADIO_BACK : STR_RADIO_IF_HUB), tr(STR_RADIO_ABOUT_A_MINUTE),
                     tr(STR_RADIO_KEEP_BATTERY), RGB_YELLOW);
    settings_decision(tr(fast ? STR_RADIO_RESTORE : STR_RADIO_INSTALL), RGB_TEAL);
}

static void render_settings_suspend(void) {
    uint64_t now = get_monotonic_ms();
    uint64_t elapsed = g_suspend_countdown_start_ms && now >= g_suspend_countdown_start_ms ?
                       (now - g_suspend_countdown_start_ms) / 1000 : 0;
    char countdown[96];
    snprintf(countdown, sizeof(countdown), tr(STR_DETAIL_SUSPENDING_IN_D_SECONDS),
             elapsed < 10 ? (int)(10 - elapsed) : 0);
    read_remote_battery();
    bool usb = !strcmp(g_battery_info.powersource, "usb");
    settings_message(tr(STR_DETAIL_SUSPEND_TO_RAM), tr(STR_DETAIL_SUSPENDS_LINUX_KERNEL_TO_RAM),
                     tr(STR_DETAIL_WAKES_ON_MOTION_OR_BUTTON),
                     usb ? tr(STR_DETAIL_NOTICE_UNPLUG_USB_TO_SUSPEND) : countdown,
                     usb ? tr(STR_DETAIL_USB_CHARGING_REJECTS_RAM_SLEEP) : tr(STR_DETAIL_PUT_REMOTE_DOWN_ON_TABLE),
                     usb ? RGB_YELLOW : RGB_TEAL);
    settings_decision(tr(STR_SUSPEND_TO_RAM_NOW), RGB_TEAL);
}

/* Learn infrared (remote_ui_ir_learn.c): what to do or what was learned, and its buttons */
static void render_settings_ir_learn(void) {
    ir_learn_info_t in;
    ui_ir_learn_info(&in);
    setting_heading(tr(STR_IR_LEARN));
    char a[96] = "", b[96] = "", c[96] = "";
    uint16_t tone = RGB_TEAL;
    switch (in.stage) {
        case IR_LEARN_RESULT:
        case IR_LEARN_SAVING:
        case IR_LEARN_SAVED:
        case IR_LEARN_SAVED_LATER:
            snprintf(a, sizeof(a), "%s", tr(STR_IR_LEARN_LEARNED));
            snprintf(b, sizeof(b), tr(STR_IR_LEARN_DETAILS), (in.carrier_hz + 500) / 1000, in.frames, in.length_ms);
            if (in.stage == IR_LEARN_SAVING) snprintf(c, sizeof(c), "%s", tr(STR_IR_LEARN_SAVING));
            else if (in.stage == IR_LEARN_SAVED) snprintf(c, sizeof(c), "%s", tr(STR_IR_LEARN_SAVED));
            else if (in.stage == IR_LEARN_SAVED_LATER) {
                snprintf(c, sizeof(c), "%s", tr(STR_IR_LEARN_SAVED_LATER));
                tone = RGB_YELLOW;
            }
            break;
        case IR_LEARN_TIMEOUT:
        case IR_LEARN_FAILED:
            snprintf(a, sizeof(a), "%s", tr(in.stage == IR_LEARN_TIMEOUT ? STR_IR_LEARN_TIMEOUT
                                             : in.no_receiver ? STR_IR_LEARN_NO_RECEIVER : STR_IR_LEARN_FAILED));
            tone = RGB_YELLOW;
            break;
        default:
            snprintf(a, sizeof(a), "%s", tr(in.stage == IR_LEARN_AGAIN ? STR_IR_LEARN_PRESS_AGAIN : STR_IR_LEARN_POINT));
            if (in.stage != IR_LEARN_AGAIN) snprintf(b, sizeof(b), "%s", tr(STR_IR_LEARN_PRESS_ONCE));
            if (in.weak) {
                snprintf(c, sizeof(c), "%s", tr(STR_IR_LEARN_WEAK));
                tone = RGB_YELLOW;
            } else {
                snprintf(c, sizeof(c), tr(STR_IR_LEARN_SECONDS), in.seconds_left);
            }
            break;
    }
    const char *lines[3] = { a, b, c };
    const font_aa_t *font = &g_font_main;
    for (int i = 0; i < 3; i++)
        if (fb_text_width_aa(lines[i], font) > FB_WIDTH - 28 || font->height > 23) font = g_theme.font_main_base;
    for (int i = 0; i < 3; i++) {
        int y = settings_top() + 7 + i * 26 + (26 - font->height) / 2 + (i == 2 ? 8 : 0);
        ui_label(14, y, FB_WIDTH - 28, font->height, lines[i], font, i < 2 ? RGB_WHITE : tone, false);
    }
    int n = ui_ir_learn_button_count();
    remote_str_id_t labels[3] = { STR_CANCEL, STR_CANCEL, STR_CANCEL };
    if (in.stage == IR_LEARN_RESULT) {
        labels[0] = STR_IR_LEARN_SEND;
        labels[1] = STR_IR_LEARN_AGAIN;
        labels[2] = STR_IR_LEARN_SAVE;
    } else if (n == 2) {
        labels[0] = STR_IR_LEARN_DONE;
        labels[1] = STR_IR_LEARN_AGAIN;
    }
    for (int i = 0; i < n; i++) {
        int y = ir_learn_button_y(i, n);
        setting_action(y, SETTINGS_ACTION_H, i);
        ui_label(14, y, FB_WIDTH - 28, SETTINGS_ACTION_H, tr(labels[i]), &g_font_title,
                 (in.stage == IR_LEARN_RESULT && i == 2) ? RGB_TEAL : RGB_WHITE, true);
    }
    /* the countdown moves while it listens */
    if (in.stage == IR_LEARN_LISTEN || in.stage == IR_LEARN_AGAIN || in.stage == IR_LEARN_SAVING) g_screen_dirty = true;
}

static void render_settings_update(void) {
    setting_heading(tr(STR_CAT_UPDATE));
    char sw[96], image[96], battery[96];
    bool ota = g_update_ota_available && harmony_version_compare(g_hub_ota_version, HARMONY_REMOTE_VERSION) > 0;
    snprintf(sw, sizeof(sw), tr(STR_DETAIL_REMOTE_SW_V_S), HARMONY_REMOTE_VERSION);
    if (!g_rf_link_connected) snprintf(image, sizeof(image), "%s", tr(STR_NOTICE_HUB_NOT_CONNECTED));
    else if (ota) snprintf(image, sizeof(image), tr(STR_DETAIL_HUB_IMAGE_S_READY), g_hub_ota_version);
    else snprintf(image, sizeof(image), "%s", tr(STR_DETAIL_HUB_IMAGE_UP_TO_DATE));

    read_remote_battery();
    bool ready = g_battery_info.charging || g_battery_info.percent >= 40;
    snprintf(battery, sizeof(battery), tr(STR_DETAIL_BATTERY_D_S), g_battery_info.percent,
             g_battery_info.charging ? tr(STR_DETAIL_CHARGING) : tr(ready ? STR_DETAIL_READY : STR_DETAIL_REQ_40));
    const char *info[] = {sw, image, battery};
    uint16_t tones[] = {RGB_WHITE, !g_rf_link_connected ? RGB_YELLOW : RGB_TEAL,
                        ready ? RGB_TEXT_MUTED : RGB_RED};
    uint16_t install = !ready || !g_rf_link_connected ? RGB_TEXT_MUTED : ota ? RGB_TEAL : RGB_WHITE;
    for (int i = 0; i < 3; i++)
        ui_label(14, SETTINGS_UPDATE_INFO_Y + SETTINGS_UPDATE_INFO_H * i, FB_WIDTH - 28,
                 SETTINGS_UPDATE_INFO_H, info[i], &g_font_main, tones[i], false);
    for (int i = 0; i < 2; i++) {
        int y = settings_action_y(i);
        setting_action(y, SETTINGS_ACTION_H, i);
        ui_label(14, y, FB_WIDTH - 28, SETTINGS_ACTION_H, tr(i ? STR_CHECK_UPDATES : STR_PULL_FIRMWARE_OTA),
                 &g_font_title, i ? RGB_WHITE : install, true);
    }
}

static void render_settings_view(settings_subview_t page, int selected) {
    if (g_has_wallpaper && page != SETTINGS_VIEW_CATEGORIES) ui_clear_panel();
    switch (page) {
        case SETTINGS_VIEW_CATEGORIES:
            render_settings_categories();
            break;
        case SETTINGS_VIEW_ACTIVITIES: {
            char app_label[96] = "";
            if (app_page_name()) snprintf(app_label, sizeof(app_label), tr(STR_APP_PAGE), app_page_name());
            const char *labels[8] = { tr(STR_CONFIRM_SWITCH), tr(STR_LANGUAGE), tr(STR_SYNC_CONFIG_HUB), tr(STR_ACTIVITY_ORDER), tr(STR_NUMPAD_ENABLE), tr(STR_ROW_SIZE), tr(STR_ACTIVITY_PAGES), app_label };
            const char *row_val = (g_row_size == ROW_SIZE_LARGE) ? tr(STR_FONT_LARGE)
                                : (g_row_size == ROW_SIZE_XLARGE ? tr(STR_FONT_XLARGE) : tr(STR_FONT_NORMAL));
            char values[8][32];
            snprintf(values[0], sizeof(values[0]), "%s", g_confirm_activity ? tr(STR_CONFIRM_PROMPT) : tr(STR_CONFIRM_INSTANT));
            snprintf(values[1], sizeof(values[0]), "%s", remote_lang_name(g_language));
            snprintf(values[2], sizeof(values[0]), "v%d %s", g_config_version, g_update_config_available ? tr(STR_BADGE_NEW) : tr(STR_BADGE_OK));
            snprintf(values[3], sizeof(values[0]), "%s", g_activity_order == ACTIVITY_ORDER_MOST_USED ? tr(STR_DETAIL_MOST_USED) : tr(STR_DETAIL_YOURS));
            snprintf(values[4], sizeof(values[0]), "%s", g_numpad_enabled ? tr(STR_DETAIL_ON) : tr(STR_DETAIL_OFF));
            snprintf(values[5], sizeof(values[0]), "%s", row_val);
            snprintf(values[6], sizeof(values[0]), "%s", g_activity_pages ? tr(STR_DETAIL_ON) : tr(STR_DETAIL_OFF));
            snprintf(values[7], sizeof(values[0]), "%s", app_page_id() ? tr(STR_DETAIL_ON) : tr(STR_DETAIL_OFF));
            uint16_t cols[8] = {
                g_confirm_activity ? RGB_GREEN : RGB_TEXT_MUTED,
                RGB_TEAL,
                g_update_config_available ? RGB_YELLOW : RGB_TEAL,
                RGB_TEAL,
                g_numpad_enabled ? RGB_GREEN : RGB_RED,
                RGB_TEAL,
                g_activity_pages ? RGB_GREEN : RGB_TEXT_MUTED,
                app_page_id() ? RGB_GREEN : RGB_TEXT_MUTED
            };
            static const setting_icon_t icons[8] = {
                { NULL, "settings/checkmark" },
                { "settings/language", "footer/settings" },
                { "settings/sync", "footer/devices" },
                { "settings/order", "footer/menu" },
                { "settings/keypad", "footer/menu" },
                { "settings/row_height", "footer/menu" },
                { "settings/pages", "footer/menu" },
                { "settings/app_page", "footer/menu" },
            };
            const setting_control_t controls[8] = {
                [4] = toggle(g_numpad_enabled),
                [6] = toggle(g_activity_pages),
                [7] = toggle(app_page_id() != NULL)
            };
            render_settings_items(page, selected, tr(STR_CAT_CONFIG), app_label[0] ? 8 : 7, labels, values, cols, icons, controls);
            break;
        }
        case SETTINGS_VIEW_THEME_PICKER:
            render_theme_picker();
            break;
        case SETTINGS_VIEW_THEME_SCHEDULE: {
            const char *labels[] = { tr(STR_THEME_MANUAL), tr(STR_THEME_AUTO),
                tr(STR_THEME_DAY), tr(STR_THEME_NIGHT), tr(STR_NIGHT_START), tr(STR_NIGHT_END),
                tr(STR_ICON_PRIORITY) };
            char values[SETTINGS_THEME_COUNT][32] = {{0}};
            schedule_label(values[SETTINGS_COLOUR], g_theme_manual);
            snprintf(values[1], sizeof(values[1]), "%s", tr(g_theme_auto ? STR_THEME_ON : STR_THEME_OFF));
            schedule_label(values[2], g_theme_day);
            schedule_label(values[3], g_theme_night);
            format_hour(g_night_start_hour, values[4], sizeof(values[4]));
            format_hour(g_night_end_hour, values[5], sizeof(values[5]));
            schedule_label(values[SETTINGS_ICON_PRIORITY],
                           tr(g_prefer_theme_icons ? STR_ICON_THEME : STR_ICON_SYNCED));
            static const setting_icon_t icons[SETTINGS_THEME_COUNT] = {
                { "settings/theme", "hue/color" }, { "settings/sync", "footer/settings" },
                { NULL, "hue/brightness" }, { NULL, "clock_small" },
                { "settings/lights", "juniperHomeAutomation/lamp_on" }, { "settings/sunrise", "clock_small" },
                { "settings/icon_source", "footer/menu" }
            };
            const setting_control_t controls[SETTINGS_THEME_COUNT] = {
                [SETTINGS_COLOUR] = SUBPAGE, [SETTINGS_AUTO] = toggle(g_theme_auto),
                [SETTINGS_DAY] = SUBPAGE, [SETTINGS_NIGHT] = SUBPAGE
            };
            render_settings_items(page, selected, tr(STR_DISPLAY_THEME), SETTINGS_THEME_COUNT, labels, values, NULL,
                                  g_theme.glass_controls || g_theme.menus != MENUS_DEFAULT ? icons : NULL, controls);
            break;
        }
        case SETTINGS_VIEW_HOME_LAYOUT:
            render_layout(selected);
            break;
        case SETTINGS_VIEW_HOME_GRID:
        case SETTINGS_VIEW_ACTIVITY_GRID:
            render_grid_picker(page, selected);
            break;
        case SETTINGS_VIEW_HOME_STYLE:
        case SETTINGS_VIEW_ROW_HEIGHT: {
            bool home = page == SETTINGS_VIEW_HOME_STYLE;
            const char *heights[] = { tr(STR_FONT_NORMAL), tr(STR_FONT_LARGE), tr(STR_FONT_XLARGE) };
            int count = home ? HOME_LAYOUT_COUNT : ROW_SIZE_COUNT;
            int current = home ? g_home_layout : g_row_size;
            setting_heading(tr(home ? STR_HOME_SCREEN_STYLE : STR_ROW_SIZE));
            if (g_theme.menus != MENUS_DEFAULT) {
                const char *names[HOME_LAYOUT_COUNT + ROW_SIZE_COUNT];
                for (int i = 0; i < count; i++) names[i] = home ? tr(home_styles[i]) : heights[i];
                if (g_theme.menus == MENUS_CARDS) render_cards(page, selected, current, names, NULL, NULL, NULL, NULL);
                else render_choice_rows(page, count, current, selected, names, NULL);
                break;
            }
            int h = settings_list_height(page, count);
            for (int i = 0; i < count; i++) {
                picker_rect_t r = { LAYOUT_MARGIN, settings_list_y(page, i, h),
                                    FB_WIDTH - 2 * LAYOUT_MARGIN, h };
                layout_card(r, i == current || (ui_key_focus() && i == selected));
                ui_label(r.x + 10, r.y, r.w - 20, r.h, home ? tr(home_styles[i]) : heights[i],
                         &g_font_main, RGB_WHITE, false);
            }
            break;
        }
        case SETTINGS_VIEW_DISPLAY: {
            const char *labels[SETTINGS_DISPLAY_COUNT] = {
                tr(STR_DISPLAY_BRIGHTNESS), tr(STR_DISPLAY_TIMEOUT), tr(STR_BTN_BACKLIGHT),
                tr(STR_BTN_BACKLIGHT_LEVEL),
                tr(STR_FONT_SIZE), tr(STR_HOME_LAYOUT), tr(STR_DISPLAY_THEME), tr(STR_SNAP_ROWS)
            };
            const char *const layouts[HOME_LAYOUT_COUNT] = {
                tr(STR_DETAIL_THEME), tr(STR_DETAIL_LIST), tr(STR_DETAIL_GRID), tr(STR_DETAIL_CAROUSEL)
            };
            char values[SETTINGS_DISPLAY_COUNT][32];
            snprintf(values[SETTINGS_DISPLAY_BRIGHTNESS], sizeof(values[0]), tr(STR_DETAIL_FORMAT_LVL_D), g_brightness_val);
            snprintf(values[SETTINGS_DISPLAY_TIMEOUT], sizeof(values[0]), tr(STR_DETAIL_FORMAT_DS), g_timeout_seconds);
            snprintf(values[SETTINGS_DISPLAY_KEYS], sizeof(values[0]), "%s", g_btn_backlight_mode == 0 ?
                     tr(STR_DETAIL_OFF) : (g_btn_backlight_mode == 1 ? tr(STR_DETAIL_ON) : tr(STR_DETAIL_NIGHT)));
            snprintf(values[SETTINGS_DISPLAY_KEYS_LEVEL], sizeof(values[0]), tr(STR_DETAIL_FORMAT_LVL_D), g_btn_backlight_level);
            /* Activities / menus: a card has room for both, a row only for the one they share */
            values[SETTINGS_DISPLAY_FONT][0] = '\0';
            if (menu_font_size() == g_font_size)
                snprintf(values[SETTINGS_DISPLAY_FONT], sizeof(values[0]), "%s", text_size_name(g_font_size));
            else if (g_theme.menus == MENUS_CARDS &&
                     snprintf(values[SETTINGS_DISPLAY_FONT], sizeof(values[0]), "%s / %s", text_size_name(g_font_size),
                              text_size_name(menu_font_size())) >= (int)sizeof(values[0]))
                values[SETTINGS_DISPLAY_FONT][0] = '\0';
            snprintf(values[SETTINGS_DISPLAY_LAYOUT], sizeof(values[0]), "%s", layouts[g_home_layout]);
            snprintf(values[SETTINGS_DISPLAY_THEME], sizeof(values[0]), "%s", g_theme.label);
            snprintf(values[SETTINGS_DISPLAY_SNAP_ROWS], sizeof(values[0]), "%s",
                     g_snap_rows ? tr(STR_DETAIL_ON) : tr(STR_DETAIL_OFF));
            uint16_t cols[SETTINGS_DISPLAY_COUNT] = {
                RGB_TEAL, RGB_TEAL, g_btn_backlight_mode == 0 ? RGB_TEXT_MUTED :
                    (g_btn_backlight_mode == 1 ? RGB_TEAL : RGB_YELLOW),
                RGB_TEAL, RGB_TEAL, RGB_TEAL, RGB_TEAL,
                g_snap_rows ? RGB_GREEN : RGB_TEAL
            };
            static const setting_icon_t icons[SETTINGS_DISPLAY_COUNT] = {
                { NULL, "hue/brightness" },
                { NULL, "commands/145" },
                { "settings/lights", "juniperHomeAutomation/lamp_on" },
                { NULL, "hue/brightness" },
                { "settings/type", "footer/settings" },
                { "settings/layout", "footer/menu" },
                { "settings/theme", "hue/color" },
                { "settings/snap_rows", "footer/menu" },
            };
            const setting_control_t controls[SETTINGS_DISPLAY_COUNT] = {
                [SETTINGS_DISPLAY_BRIGHTNESS] = BRIGHTNESS, [SETTINGS_DISPLAY_THEME] = SUBPAGE,
                [SETTINGS_DISPLAY_FONT] = SUBPAGE, [SETTINGS_DISPLAY_LAYOUT] = SUBPAGE,
                [SETTINGS_DISPLAY_SNAP_ROWS] = toggle(g_snap_rows)
            };
            render_settings_items(page, selected, tr(STR_CAT_DISPLAY), SETTINGS_DISPLAY_COUNT, labels, values, cols, icons, controls);
            break;
        }
        case SETTINGS_VIEW_TEXT_SIZE: {
            const char *labels[2] = { tr(STR_ACTIVITIES), tr(STR_MENUS) };
            char values[2][32];
            snprintf(values[0], sizeof(values[0]), "%s", text_size_name(g_font_size));
            snprintf(values[1], sizeof(values[1]), "%s", text_size_name(menu_font_size()));
            static const setting_icon_t icons[2] = {
                { "settings/type", "footer/settings" }, { "settings/preferences", "footer/menu" }
            };
            render_settings_items(page, selected, tr(STR_FONT_SIZE), 2, labels, values, NULL, icons, NULL);
            break;
        }
        case SETTINGS_VIEW_TOUCH: {
            /* The navigation keys are set per activity in the Hub's remote map, not here */
            const char *labels[6] = { tr(STR_TOUCHSCREEN), tr(STR_CAP_BUTTONS), tr(STR_TOUCH_SENSITIVITY),
                                      tr(STR_HAPTIC_FEEDBACK),
                                      tr(remote_keys_activities_devices() ? STR_DEVICES_KEY : STR_HOME_KEY),
                                      tr(STR_BREADCRUMBS) };
            char values[6][32];
            snprintf(values[0], sizeof(values[0]), "%s", g_touch_enabled ? tr(STR_DETAIL_ON) : tr(STR_DETAIL_OFF));
            snprintf(values[1], sizeof(values[1]), "%s", g_cap_buttons_enabled ? tr(STR_DETAIL_ON) : tr(STR_DETAIL_OFF));
            const char *sens_names[] = { "", tr(STR_DETAIL_LOW), tr(STR_DETAIL_NORMAL), tr(STR_DETAIL_HIGH) };
            int s_idx = (g_touch_sensitivity >= 1 && g_touch_sensitivity <= 3) ? g_touch_sensitivity : 2;
            snprintf(values[2], sizeof(values[2]), "%s", sens_names[s_idx]);
            if (g_haptic_ms > 0) snprintf(values[3], sizeof(values[3]), "%d ms", g_haptic_ms);
            else snprintf(values[3], sizeof(values[3]), "%s", tr(STR_DETAIL_FORMAT_OFF));
            snprintf(values[4], sizeof(values[4]), "%s", tr(home_opens_activities() ? STR_ACTIVITIES : STR_DEVICES));
            snprintf(values[5], sizeof(values[5]), "%s", g_breadcrumbs ? tr(STR_DETAIL_ON) : tr(STR_DETAIL_OFF));
            uint16_t cols[6] = {
                g_touch_enabled ? RGB_GREEN : RGB_RED,
                g_cap_buttons_enabled ? RGB_GREEN : RGB_RED,
                RGB_TEAL,
                g_haptic_ms > 0 ? RGB_GREEN : RGB_RED, RGB_TEAL,
                g_breadcrumbs ? RGB_GREEN : RGB_RED
            };
            /* The last row shows the key as printed: the Devices footer icon, or a house */
            const setting_icon_t icons[6] = {
                { NULL, "gesture/hint" },
                { "settings/softkeys", "footer/devices" },
                { "settings/touch", "gesture/gesturehand" },
                { "settings/vibration", "footer/gesture_cue" },
                remote_keys_activities_devices() ? (setting_icon_t){ NULL, "footer/devices" }
                                                 : (setting_icon_t){ "controls/home", "footer/wiihome" },
                { NULL, "settings/checkmark" },
            };
            const setting_control_t controls[6] = {
                [0] = toggle(g_touch_enabled), [1] = toggle(g_cap_buttons_enabled), [5] = toggle(g_breadcrumbs)
            };
            render_settings_items(page, selected, tr(STR_CAT_TOUCH), 6, labels, values, cols, icons, controls);
            break;
        }
        case SETTINGS_VIEW_POWER: {
            const char *labels[SETTINGS_POWER_COUNT] = {
                tr(STR_TILT_WAKE), tr(STR_CLEAN_WAKE), tr(STR_DEEP_STANDBY),
                tr(STR_BATTERY_LEVEL), tr(STR_BATTERY_DISPLAY), tr(STR_SUSPEND_RAM)
            };
            char values[SETTINGS_POWER_COUNT][32] = {{0}};
            snprintf(values[SETTINGS_POWER_TILT], sizeof(values[0]), "%s", tr(g_gyro_enabled ? STR_DETAIL_ON : STR_DETAIL_OFF));
            snprintf(values[SETTINGS_POWER_CLEAN_WAKE], sizeof(values[0]), "%s", tr(g_clean_wake ? STR_DETAIL_ON : STR_DETAIL_OFF));
            if (g_deep_standby_min > 0)
                snprintf(values[SETTINGS_POWER_STANDBY], sizeof(values[0]), tr(STR_DETAIL_FORMAT_DM), g_deep_standby_min);
            else
                snprintf(values[SETTINGS_POWER_STANDBY], sizeof(values[0]), "%s",
                         tr(g_deep_standby_min == 0 ? STR_DETAIL_FORMAT_NEVER : STR_DETAIL_FORMAT_AT_ONCE));
            /* Voltage and charging details remain available by tapping Battery level. */
            read_remote_battery();
            snprintf(values[SETTINGS_POWER_BATTERY], sizeof(values[0]), "%d%%", g_battery_info.percent);
            const remote_str_id_t modes[] = { STR_BATTERY_ICON, STR_BATTERY_PERCENT, STR_BATTERY_FILLED,
                                              STR_BATTERY_LEVEL_NUMBER };
            _Static_assert(sizeof(modes) / sizeof(modes[0]) == BATTERY_DISPLAY_COUNT, "a name for every battery display");
            snprintf(values[SETTINGS_POWER_BATTERY_DISPLAY], sizeof(values[0]), "%s", tr(modes[g_battery_display]));
            uint16_t cols[SETTINGS_POWER_COUNT] = {
                g_gyro_enabled ? RGB_TEAL : RGB_TEXT_MUTED,
                g_clean_wake ? RGB_TEAL : RGB_TEXT_MUTED,
                g_deep_standby_min == 0 ? RGB_YELLOW : RGB_TEAL,
                g_battery_info.percent < 20 ? RGB_RED : RGB_TEAL,
                RGB_TEAL, RGB_TEAL
            };
            static const setting_icon_t icons[SETTINGS_POWER_COUNT] = {
                { "settings/motion", "footer/flip" },
                { "settings/cleanwake", "battery/level100" },
                { NULL, "footer/footermenu_sleeptimer" },
                { NULL, "battery/level100" },
                { NULL, "battery/level100" },
                { NULL, "clock_small" },
            };
            const setting_control_t controls[SETTINGS_POWER_COUNT] = {
                [SETTINGS_POWER_TILT] = toggle(g_gyro_enabled),
                [SETTINGS_POWER_CLEAN_WAKE] = toggle(g_clean_wake),
                [SETTINGS_POWER_SUSPEND_ITEM] = SUBPAGE
            };
            render_settings_items(page, selected, tr(STR_CAT_POWER), SETTINGS_POWER_COUNT, labels, values, cols, icons, controls);
            break;
        }
        case SETTINGS_VIEW_SYSTEM: {
            const char *labels[SETTINGS_SYSTEM_COUNT] = {
                tr(STR_RF_PAIRING_LINK), tr(STR_DEBUG_LOGGING), tr(STR_CLOCK_FORMAT), tr(STR_IR_LEARN),
                tr(STR_RADIO_SPEED), tr(STR_REBOOT_REMOTE), tr(STR_FACTORY_RESET)
            };
            /* Learn infrared: muted on a remote without a receiver it can use (a notice says so) */
            bool ir_rx = (remote_ir_caps() & RF_CAP_IR_RX) != 0;
            char values[SETTINGS_SYSTEM_COUNT][32] = {{0}};
            snprintf(values[SETTINGS_SYSTEM_HUB], sizeof(values[0]), "%s", tr(g_rf_link_connected ? STR_DETAIL_LINKED : STR_DETAIL_OPEN));
            snprintf(values[SETTINGS_SYSTEM_DEBUG], sizeof(values[0]), "%s", tr(g_debug_logging ? STR_DETAIL_ON : STR_DETAIL_OFF));
            snprintf(values[SETTINGS_SYSTEM_CLOCK], sizeof(values[0]), "%s", g_clock_format == CLOCK_FORMAT_12H ? "12h" : "24h");
            const bool radio = remote_radio_supported(), radio_fast = remote_radio_is_fast();
            snprintf(values[SETTINGS_SYSTEM_RADIO], sizeof(values[0]), "%s", tr(radio_fast ? STR_DETAIL_ON : STR_DETAIL_OFF));
            uint16_t cols[SETTINGS_SYSTEM_COUNT] = {
                g_rf_link_connected ? RGB_TEAL : RGB_YELLOW,
                g_debug_logging ? RGB_TEAL : RGB_TEXT_MUTED, RGB_TEAL, ir_rx ? RGB_TEAL : RGB_TEXT_MUTED,
                radio && radio_fast ? RGB_TEAL : RGB_TEXT_MUTED, RGB_TEAL, RGB_RED
            };
            static const setting_icon_t icons[SETTINGS_SYSTEM_COUNT] = {
                { "settings/hub", "pairing/connectHub" },
                { "settings/log", "header/charging" },
                { NULL, "commands/145" },
                { "settings/infrared", "footer/devices" },
                { "settings/motion", "footer/flip" },
                { "settings/restart", "home/power_icon" },
                { "settings/restore", "footer/close" },
            };
            const setting_control_t controls[SETTINGS_SYSTEM_COUNT] = {
                SUBPAGE, toggle(g_debug_logging), VALUE, SUBPAGE, SUBPAGE, SUBPAGE, SUBPAGE
            };
            render_settings_items(page, selected, tr(STR_CAT_SYSTEM), SETTINGS_SYSTEM_COUNT, labels, values, cols, icons, controls);
            break;
        }
        case SETTINGS_VIEW_UPDATE:
            render_settings_update();
            break;
        case SETTINGS_VIEW_REBOOT:
            render_settings_reboot();
            break;
        case SETTINGS_VIEW_RADIO:
            render_settings_radio();
            break;
        case SETTINGS_VIEW_SUSPEND:
            render_settings_suspend();
            break;
        case SETTINGS_VIEW_FACTORY_RESET:
            render_settings_factory_reset();
            break;
        case SETTINGS_VIEW_IR_LEARN:
            render_settings_ir_learn();
            break;
        default:
            render_settings_categories();
            break;
    }
}

void render_settings_screen(void) {
    render_settings_view(g_settings_subview, g_selected_sub_item);
}

/* A right swipe can stop or reverse at any point. Its preview must agree
 * with Back without committing a selection or cancelling a countdown. */
settings_subview_t settings_parent(int *row) {
    switch (g_settings_subview) {
        case SETTINGS_VIEW_REBOOT:
        case SETTINGS_VIEW_FACTORY_RESET:
            *row = g_settings_subview == SETTINGS_VIEW_REBOOT ? SETTINGS_SYSTEM_REBOOT : SETTINGS_SYSTEM_RESET;
            return SETTINGS_VIEW_SYSTEM;
        case SETTINGS_VIEW_SUSPEND:
            *row = SETTINGS_POWER_SUSPEND_ITEM;
            return SETTINGS_VIEW_POWER;
        case SETTINGS_VIEW_IR_LEARN:
            *row = SETTINGS_SYSTEM_IR_LEARN;
            return SETTINGS_VIEW_SYSTEM;
        case SETTINGS_VIEW_RADIO:
            *row = SETTINGS_SYSTEM_RADIO;
            return SETTINGS_VIEW_SYSTEM;
        case SETTINGS_VIEW_THEME_PICKER:
            *row = settings_theme_picker_row();
            return SETTINGS_VIEW_THEME_SCHEDULE;
        case SETTINGS_VIEW_TEXT_SIZE:
            *row = SETTINGS_DISPLAY_FONT;
            return SETTINGS_VIEW_DISPLAY;
        case SETTINGS_VIEW_HOME_LAYOUT:
            *row = SETTINGS_DISPLAY_LAYOUT;
            return SETTINGS_VIEW_DISPLAY;
        case SETTINGS_VIEW_HOME_STYLE:
        case SETTINGS_VIEW_HOME_GRID:
        case SETTINGS_VIEW_ACTIVITY_GRID:
        case SETTINGS_VIEW_ROW_HEIGHT:
            *row = SETTINGS_HOME_LAYOUT + (g_settings_subview - SETTINGS_VIEW_HOME_STYLE);
            return SETTINGS_VIEW_HOME_LAYOUT;
        case SETTINGS_VIEW_THEME_SCHEDULE:
            *row = SETTINGS_DISPLAY_THEME;
            return SETTINGS_VIEW_DISPLAY;
        default:
            *row = (int)g_settings_subview - SETTINGS_VIEW_ACTIVITIES;
            return SETTINGS_VIEW_CATEGORIES;
    }
}

void render_settings_parent(void) {
    int row;
    settings_subview_t page = settings_parent(&row);
    render_settings_view(page, row);
}
