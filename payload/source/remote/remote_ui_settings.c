#include "remote_ui.h"
#include "remote_fb.h"
#include "remote_power.h"
#include "remote_config.h"
#include "remote_rf.h"
#include "harmony_version.h"
#include "remote_ui_scroll.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/reboot.h>

/* Only the palette and labels are kept here. Moving focus never loads
 * theme assets, changes the schedule or writes a preference. */
static theme_preview_t *s_previews;
static int s_preview_count;
static theme_pick_t s_pick;

static const char *picker_current(void) {
    return s_pick == THEME_PICK_DAY ? g_theme_day :
           s_pick == THEME_PICK_NIGHT ? g_theme_night : g_theme_manual;
}

/* The wallpaper pickers. A Wallpaper On/Off switch first, then the wallpaper in use (highlighted),
 * then the rest of the current theme's own, under the theme's name. All: then every other installed
 * theme's, then Logitech's stock ones, each group under its name. One theme's: only that first
 * group, opened when a theme with several is picked (or picked again). Item 0 is the switch,
 * item i + 1 is s_walls[i]. */
#define MAX_WALLS       32
#define MAX_WALL_GROUPS 10
#define STOCK_WALL_DIR  "/opt/luadraws/appscommon/asset/background"
typedef struct { int x, y, w, h; } picker_rect_t;
static struct { char name[24], path[96]; picker_rect_t r; } s_walls[MAX_WALLS];
static struct { char name[24]; int y; } s_wall_groups[MAX_WALL_GROUPS];
static int s_wall_count, s_wall_group_count, s_wall_bottom;
static bool s_wall_all;
static theme_pick_t s_wall_from;   /* the theme list a theme's wallpapers were opened from */

#define WALL_W          72
#define WALL_PREVIEW_H  96
#define WALL_H          (WALL_PREVIEW_H + 22)
#define WALL_PITCH      (WALL_H + 6)
#define WALL_HEADING_H  20

static bool wall_listed(const char *path) {
    for (int i = 0; i < s_wall_count; i++) if (!strcmp(s_walls[i].path, path)) return true;
    return false;
}

static void wall_group(const char *name, char names[][24], char paths[][96], int n) {
    int added = 0;
    for (int i = 0; i < n && s_wall_count < MAX_WALLS; i++) {
        if (wall_listed(paths[i])) continue;
        if (!added && s_wall_group_count == MAX_WALL_GROUPS) return;
        if (!added) snprintf(s_wall_groups[s_wall_group_count++].name, sizeof(s_wall_groups[0].name), "%.23s", name);
        snprintf(s_walls[s_wall_count].name, sizeof(s_walls[0].name), "%.23s", names[i]);
        snprintf(s_walls[s_wall_count].path, sizeof(s_walls[0].path), "%.95s", paths[i]);
        s_walls[s_wall_count].r.x = s_wall_group_count - 1;   /* its group, until the layout */
        s_wall_count++;
        added++;
    }
}

static int stock_wall_cmp(const void *a, const void *b) { return strcmp((const char *)a, (const char *)b); }

static int s_wall_own;   /* the first group's cards: the one in use and the theme's own */

static void build_wallpapers(bool all) {
    static char names[MAX_WALLS][24], paths[MAX_WALLS][96];
    (void)all;   /* both lists are built whole: a wallpaper in use from elsewhere needs its name */
    s_wall_count = s_wall_group_count = 0;
    int n = 0;
    for (int i = 0; i < g_theme.wallpaper_count && n < MAX_WALLS; i++, n++) {
        snprintf(names[n], 24, "%.23s", g_theme.wallpapers[i].name);
        snprintf(paths[n], 96, "%.95s", g_theme.wallpapers[i].path);
    }
    if (n == 0 && g_theme.wallpaper_default[0] && strcmp(g_theme.wallpaper_default, "none")) {
        snprintf(names[0], 24, "%.23s", g_theme.label);
        snprintf(paths[0], 96, "%.95s", g_theme.wallpaper_default);
        n = 1;
    }
    wall_group(g_theme.label, names, paths, n);
    s_wall_own = s_wall_count;
    theme_preview_t *themes;
    int count = theme_list_previews(&themes);
    for (int t = 0; t < count; t++) {
        if (!strcmp(themes[t].name, g_theme.name)) continue;
        n = theme_wallpapers_of(themes[t].name, names, paths, MAX_WALLS);
        wall_group(themes[t].label, names, paths, n);
    }
    free(themes);
    char dirbuf[160];
    DIR *dir = opendir(remote_fs_path(STOCK_WALL_DIR, dirbuf, sizeof(dirbuf)));
    static char files[MAX_WALLS][64];
    int nf = 0;
    struct dirent *e;
    while (dir && (e = readdir(dir)) != NULL && nf < MAX_WALLS) {
        size_t len = strlen(e->d_name);
        /* Logitech's 240x320 backgrounds are named by a UUID; skip the _small copies and boxes */
        if (len < 40 || len >= sizeof(files[0]) || strcmp(e->d_name + len - 4, ".png") || strstr(e->d_name, "_small")) continue;
        snprintf(files[nf++], sizeof(files[0]), "%.63s", e->d_name);
    }
    if (dir) closedir(dir);
    qsort(files, (size_t)nf, sizeof(files[0]), stock_wall_cmp);
    for (int i = 0; i < nf; i++) {
        snprintf(names[i], 24, "Logitech %d", i + 1);
        snprintf(paths[i], 96, STOCK_WALL_DIR "/%.50s", files[i]);
    }
    wall_group("Logitech", names, paths, nf);
}

/* The wallpaper in use moves to the front, into the theme's group (made for it when the theme has
   none of its own); the list of one theme's keeps that group only */
static void order_wallpapers(bool all) {
    int cur = -1;
    for (int i = 0; i < s_wall_count; i++) if (!strcmp(s_walls[i].path, g_theme.wallpaper)) cur = i;
    if (cur >= s_wall_own) {
        if (s_wall_own == 0) {   /* a group for the theme, ahead of the others */
            if (s_wall_group_count == MAX_WALL_GROUPS) s_wall_group_count--;
            memmove(&s_wall_groups[1], &s_wall_groups[0], sizeof(s_wall_groups[0]) * (size_t)s_wall_group_count);
            s_wall_group_count++;
            snprintf(s_wall_groups[0].name, sizeof(s_wall_groups[0].name), "%.23s", g_theme.label);
            for (int i = 0; i < s_wall_count; i++) s_walls[i].r.x++;
        }
        s_walls[cur].r.x = 0;
        s_wall_own++;
    }
    if (cur > 0) {
        __typeof__(s_walls[0]) in_use = s_walls[cur];
        memmove(&s_walls[1], &s_walls[0], sizeof(s_walls[0]) * (size_t)cur);
        s_walls[0] = in_use;
    }
    if (!all) { s_wall_count = s_wall_own; s_wall_group_count = s_wall_own ? 1 : 0; }
}

/* Cards three to a row; in the list of all, each group starts a row under its heading */
#define WALL_SWITCH_H   38

static void layout_wallpapers(void) {
    int y = SETTINGS_LIST_Y + 4 + WALL_SWITCH_H + 6, col = 0, group = -1;
    for (int i = 0; i < s_wall_count; i++) {
        int g = s_walls[i].r.x;
        if (g != group) {
            if (col) { y += WALL_PITCH; col = 0; }
            group = g;
            if (s_wall_all) { s_wall_groups[g].y = y; y += WALL_HEADING_H; }
        }
        int c = remote_lang_is_rtl() ? 2 - col : col;
        s_walls[i].r = (picker_rect_t){ 8 + c * (WALL_W + 4), y, WALL_W, WALL_H };
        if (++col == 3) { col = 0; y += WALL_PITCH; }
    }
    s_wall_bottom = s_wall_count ? s_walls[s_wall_count - 1].r.y + WALL_H : SETTINGS_LIST_Y;
}

static int wallpaper_current_index(void) {
    for (int i = 0; i < s_wall_count; i++) if (!strcmp(s_walls[i].path, g_theme.wallpaper)) return i;
    return -1;
}

static void open_wallpapers(bool all, theme_pick_t from) {
    pthread_mutex_lock(&g_render_mutex);
    s_wall_all = all;
    s_wall_from = from;
    build_wallpapers(all);
    order_wallpapers(all);
    layout_wallpapers();
    s_pick = THEME_PICK_WALLPAPER;
    s_preview_count = s_wall_count + 1;
    g_selected_sub_item = wallpaper_current_index() + 1;   /* the one in use, else the switch */
    g_settings_subview = SETTINGS_VIEW_THEME_PICKER;
    list_scroll_reopen();
    pthread_mutex_unlock(&g_render_mutex);
}

bool settings_open_theme_wallpapers(theme_pick_t from) {
    if (g_theme.wallpaper_count < 2) return false;
    open_wallpapers(false, from);
    return true;
}

bool settings_wallpaper_list_all(void) { return s_wall_all; }

/* The list again after the switch changed the wallpaper in use, with the switch selected */
void settings_wallpapers_refresh(void) {
    if (s_pick != THEME_PICK_WALLPAPER) return;
    open_wallpapers(s_wall_all, s_wall_from);
    g_selected_sub_item = 0;
}

/* Colour themes and Graphic themes each list their own kind; Day and Night theme list both */
void settings_open_theme_picker(theme_pick_t pick) {
    if (pick == THEME_PICK_WALLPAPER) {   /* Themes > Wallpaper: every wallpaper on the remote */
        open_wallpapers(true, THEME_PICK_WALLPAPER);
        return;
    }
    theme_preview_t *previews;
    int count = theme_list_previews(&previews), kept = 0;
    if (!count) return;
    for (int i = 0; i < count; i++) {
        bool keep = pick == THEME_PICK_GRAPHIC ? previews[i].graphic :
                    pick == THEME_PICK_COLOUR ? !previews[i].graphic : true;
        if (keep) previews[kept++] = previews[i];
    }
    if (!kept) { free(previews); return; }
    pthread_mutex_lock(&g_render_mutex);
    free(s_previews);
    s_previews = previews;
    s_preview_count = kept;
    s_pick = pick;
    g_selected_sub_item = 0;
    for (int i = 0; i < kept; ++i)
        if (!strcmp(previews[i].name, picker_current())) g_selected_sub_item = i;
    g_settings_subview = SETTINGS_VIEW_THEME_PICKER;
    list_scroll_reopen();
    pthread_mutex_unlock(&g_render_mutex);
}

theme_pick_t settings_theme_pick(void) { return s_pick; }

int settings_theme_picker_row(void) {
    if (s_pick == THEME_PICK_WALLPAPER)
        return s_wall_all ? SETTINGS_WALLPAPER : s_wall_from == THEME_PICK_GRAPHIC ? SETTINGS_GRAPHIC : SETTINGS_COLOUR;
    return s_pick == THEME_PICK_GRAPHIC ? SETTINGS_GRAPHIC :
           s_pick == THEME_PICK_DAY ? SETTINGS_DAY :
           s_pick == THEME_PICK_NIGHT ? SETTINGS_NIGHT : SETTINGS_COLOUR;
}

const char *settings_theme_choice(int idx) {
    if (s_pick == THEME_PICK_WALLPAPER)   /* the wallpaper's remote path */
        return idx >= 1 && idx <= s_wall_count ? s_walls[idx - 1].path : NULL;
    return idx >= 0 && idx < s_preview_count ? s_previews[idx].name : NULL;
}

int get_settings_sub_count(void) {
    switch (g_settings_subview) {
        case SETTINGS_VIEW_CATEGORIES: return 6;
        case SETTINGS_VIEW_ACTIVITIES: return 7;
        case SETTINGS_VIEW_DISPLAY:    return SETTINGS_DISPLAY_COUNT;
        case SETTINGS_VIEW_THEME_SCHEDULE: return SETTINGS_THEME_COUNT;
        case SETTINGS_VIEW_THEME_TIMES: return SETTINGS_TIMES_COUNT;
        case SETTINGS_VIEW_THEME_PICKER: return s_preview_count;
        case SETTINGS_VIEW_TOUCH:      return 7;
        case SETTINGS_VIEW_POWER:      return SETTINGS_POWER_COUNT;
        case SETTINGS_VIEW_SYSTEM:     return SETTINGS_SYSTEM_COUNT;
        case SETTINGS_VIEW_UPDATE:     return 2;
        case SETTINGS_VIEW_FACTORY_RESET: return 2;
        case SETTINGS_VIEW_REBOOT:        return 2;
        case SETTINGS_VIEW_SUSPEND:       return 2;
        default: return 0;
    }
}

/* Row geometry of the Settings pages, used by the drawing and by settings_item_at() */
#define SETTINGS_CAT_Y         UI_CONTENT_Y
#define SETTINGS_CAT_H         43
#define SETTINGS_CAT_GAP       3
#define SETTINGS_UPDATE_INFO_Y (SETTINGS_LIST_Y + 5)
#define SETTINGS_UPDATE_INFO_H 36

/* Five or six whole rows. Leave one pixel between neighbours and a little
 * more at the group boundaries. Theme has three pairs (choice, colours,
 * times). System groups pairing, logging and the clock above restart and reset. */
#define SETTINGS_GROUP_GAP 6

static int settings_group(settings_subview_t page, int i) {
    /* Seven rows fill the page only without group gaps (Touch with Swipe pages) */
    if (page == SETTINGS_VIEW_DISPLAY || page == SETTINGS_VIEW_THEME_SCHEDULE || page == SETTINGS_VIEW_TOUCH ||
        page == SETTINGS_VIEW_ACTIVITIES) return 0;
    if (page == SETTINGS_VIEW_SYSTEM) return i >= SETTINGS_SYSTEM_REBOOT;
    return i / 3;
}

static int settings_list_height(settings_subview_t page, int count) {
    /* The four-row Themes page keeps the rows of a six-row page instead of stretching them */
    if (page == SETTINGS_VIEW_THEME_SCHEDULE && count < 6) count = 6;
    int gaps = count - 1 + settings_group(page, count - 1) * SETTINGS_GROUP_GAP;
    return (FB_HEIGHT - 5 - (SETTINGS_LIST_Y + 4) - gaps) / count;
}

static int settings_list_y(settings_subview_t page, int i, int height) {
    return SETTINGS_LIST_Y + 4 + i * (height + 1) + settings_group(page, i) * SETTINGS_GROUP_GAP;
}

static int settings_action_y(int i) {
    return SETTINGS_BOTTOM_Y - (1 - i) * (SETTINGS_ACTION_H + SETTINGS_ACTION_GAP);
}

/* The theme pickers scroll as one list (remote_ui_scroll.c): rects are in list coordinates,
 * drawn list_scroll_offset() higher, between SETTINGS_LIST_Y and PICKER_BOTTOM.
 * Colour themes, Day and Night: PR #742's swatches in pairs, a last odd one full width.
 * Graphic themes: one full-width row per theme with its tile art. */
#define PICKER_BOTTOM   (FB_HEIGHT - 2)
#define SWATCH_PITCH    62
#define SWATCH_H        54
#define GRAPHIC_PITCH   63
#define GRAPHIC_H       60

static bool picker_graphic(void) { return s_pick == THEME_PICK_GRAPHIC; }
/* A graphic theme's name: between its 70 px tile and the tick, on one or two lines */
#define GRAPHIC_NAME_W  (FB_WIDTH - 16 - 3 - 70 - 10 - 30)

static picker_rect_t picker_rect(int i) {
    if (s_pick == THEME_PICK_WALLPAPER)
        return i == 0 ? (picker_rect_t){ 8, SETTINGS_LIST_Y + 4, FB_WIDTH - 16, WALL_SWITCH_H } : s_walls[i - 1].r;
    if (picker_graphic())
        return (picker_rect_t){ 8, SETTINGS_LIST_Y + 3 + i * GRAPHIC_PITCH, FB_WIDTH - 16, GRAPHIC_H };
    int pair = FB_WIDTH / 2;
    bool single = i == s_preview_count - 1 && !(i & 1);
    bool right = ((i & 1) != 0) != remote_lang_is_rtl();
    return (picker_rect_t){ right && !single ? pair + 4 : 8, SETTINGS_LIST_Y + 6 + (i / 2) * SWATCH_PITCH,
                            single ? FB_WIDTH - 16 : pair - 12, SWATCH_H };
}

bool settings_picker_geometry(list_geom_t *g) {
    if (g_current_view != VIEW_SETTINGS || g_settings_subview != SETTINGS_VIEW_THEME_PICKER || s_preview_count <= 0)
        return false;
    picker_rect_t last = picker_rect(s_preview_count - 1);
    int pitch = s_pick == THEME_PICK_WALLPAPER ? WALL_PITCH : picker_graphic() ? GRAPHIC_PITCH : SWATCH_PITCH;
    int key = 300 + (int)s_pick + (s_pick == THEME_PICK_WALLPAPER && s_wall_all ? 10 : 0);
    *g = (list_geom_t){ key, SETTINGS_LIST_Y, 4, s_preview_count, g_selected_sub_item,
                        PICKER_BOTTOM - SETTINGS_LIST_Y, pitch, last.y + last.h + 3 - SETTINGS_LIST_Y };
    return true;
}

/* The selected card in list coordinates, with room for its focus ring */
void settings_picker_item_y(int sel, int *top, int *bot) {
    picker_rect_t r = picker_rect(sel);
    int t = r.y - SETTINGS_LIST_Y - 3, b = r.y - SETTINGS_LIST_Y + r.h + 3;
    if (top) *top = t < 0 ? 0 : t;
    if (bot) *bot = b;
}

int settings_item_at(int x, int y) {
    int n = get_settings_sub_count();
    if (!n) return -1;
    if (g_settings_subview == SETTINGS_VIEW_THEME_PICKER) {
        if (y < SETTINGS_LIST_Y || y >= PICKER_BOTTOM) return -1;
        int off = list_scroll_offset();
        for (int i = 0; i < n; i++) {
            picker_rect_t r = picker_rect(i);
            r.y -= off;
            if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) return i;
        }
        return -1;
    }
    bool categories = g_settings_subview == SETTINGS_VIEW_CATEGORIES;
    bool actions = g_settings_subview == SETTINGS_VIEW_UPDATE || g_settings_subview == SETTINGS_VIEW_FACTORY_RESET ||
                   g_settings_subview == SETTINGS_VIEW_REBOOT || g_settings_subview == SETTINGS_VIEW_SUSPEND;
    int h = categories ? SETTINGS_CAT_H : actions ? SETTINGS_ACTION_H : settings_list_height(g_settings_subview, n);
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

void render_settings_categories(void) {
    int card_h = SETTINGS_CAT_H;

    const char *cat_names[6] = {
        tr(STR_CAT_CONFIG),
        tr(STR_CAT_DISPLAY),
        tr(STR_CAT_TOUCH),
        tr(STR_CAT_POWER),
        tr(STR_CAT_SYSTEM),
        tr(STR_CAT_UPDATE)
    };
    const char *cat_descs[6] = {
        tr(STR_CAT_CONFIG_DESC),
        tr(STR_CAT_DISPLAY_DESC),
        tr(STR_CAT_TOUCH_DESC),
        tr(STR_CAT_POWER_DESC),
        tr(STR_CAT_SYSTEM_DESC),
        tr(STR_CAT_UPDATE_DESC)
    };
    static const setting_icon_t cat_icons[6] = {
        { "settings/preferences", "footer/devices" },
        { NULL, "hue/brightness" },
        { NULL, "gesture/gesturehand" },
        { NULL, "footer/flip" },
        { NULL, "pairing/connectHub" },
        { "settings/download", "footer/footermenu_sleeptimer" },
    };

    static const char *const art[] = {
        "categories/preferences", "categories/display", "categories/controls",
        "categories/power", "categories/system", "categories/updates"
    };
    bool rtl = remote_lang_is_rtl();
    bool ota = g_update_ota_available && harmony_version_compare(g_hub_ota_version, HARMONY_REMOTE_VERSION) > 0;
    for (int i = 0; i < 6; i++) {
        int y = SETTINGS_CAT_Y + i * (card_h + SETTINGS_CAT_GAP);
        setting_row(y, card_h, settings_row_lit(SETTINGS_VIEW_CATEGORIES, i, i == g_selected_category),
                    i == 5 || g_theme.glass_controls);
        bool large = g_theme.glass_controls &&
                     setting_icon(rtl ? FB_WIDTH - 40 : 12, y + (card_h - 28)/2, 28,
                                  (setting_icon_t){art[i], NULL});
        bool has_icon = large || setting_icon(rtl ? FB_WIDTH - 36 : 16, y + (card_h - 20)/2, 20, cat_icons[i]);
        int inset = large ? 51 : has_icon ? 47 : 16;
        if (g_theme.glass_controls && i < 5)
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
    ui_back_heading(text, FB_WIDTH);
}

static void draw_current_tick(int cx, int cy, uint16_t ink) {
    for (int k = 0; k <= 8; k++) {
        if (k <= 4) fb_fill_rect(cx - 6 + k, cy + k, 2, 2, ink);
        fb_fill_rect(cx - 2 + k, cy + 4 - k, 2, 2, ink);
    }
}

/* PR #742's swatch: the theme's status bar, accent, text and background. Every swatch's name is
   drawn in one face, the largest that fits all of them, so the names don't change size. */
static void draw_swatch(picker_rect_t r, const theme_preview_t *preview, const font_aa_t *face,
                        bool current, bool down, bool focused) {
    const theme_palette_t *p = &preview->pal;
    fb_fill_rect(r.x, r.y, r.w, r.h, down ? p->card_sel : p->bg);
    fb_fill_rect(r.x, r.y, r.w, 17, p->status_bg);
    fb_fill_rect(r.x, r.y + 17, r.w, 1, p->divider);
    int x = remote_lang_is_rtl() ? r.x + r.w - 42 : r.x + 8;
    fb_round(x, r.y + 7, 17, 4, 1, p->accent, p->accent);
    fb_fill_rect(x + 21, r.y + 7, 4, 4, p->text);
    fb_fill_rect(x + 29, r.y + 7, 4, 4, p->text_muted);
    ui_label(r.x + 4, r.y + 18, r.w - 8, r.h - 18, preview->label, face, p->text, true);
    if (current) draw_current_tick(remote_lang_is_rtl() ? r.x + 13 : r.x + r.w - 14, r.y + 7, p->accent);
    fb_draw_rect(r.x, r.y, r.w, r.h, current ? p->accent : RGB_DIVIDER);
    if (down || focused) {
        fb_draw_rect(r.x - 2, r.y - 2, r.w + 4, r.h + 4, RGB_TEAL);
        fb_draw_rect(r.x - 3, r.y - 3, r.w + 6, r.h + 6, RGB_TEAL);
    }
}

/* Graphic themes: one row per theme, previewed by its own tile art and Watch TV icon */
static void draw_graphic_row(picker_rect_t r, const theme_preview_t *preview, const font_aa_t *face,
                             bool current, bool down, bool focused) {
    bool rtl = remote_lang_is_rtl();
    fb_fill_rect(r.x, r.y, r.w, r.h, down || current ? RGB_CARD_SEL : RGB_CARD);
    const int tw = 70, th = 54;
    int tx = rtl ? r.x + r.w - 3 - tw : r.x + 3, ty = r.y + (r.h - th) / 2;
    char path[128];
    snprintf(path, sizeof(path), THEME_DIR "/%s/grid/tile.png", preview->name);
    if (!blit_png_file(tx, ty, tw, th, path)) fb_fill_rect(tx, ty, tw, th, preview->pal.card);
    snprintf(path, sizeof(path), THEME_DIR "/%s/icons/watchtv_small.png", preview->name);
    blit_png_logo(tx + (tw - 26) / 2, ty + 6, 26, 26, path, true, false);
    const char *sample = "WATCH TV";
    const font_aa_t *small = g_theme.font_main_base;
    fb_draw_text_aa(tx + (tw - fb_text_width_aa(sample, small)) / 2, ty + th - small->height - 4, sample,
                    RGB_WHITE, small);
    ui_label(rtl ? r.x + 30 : tx + tw + 10, r.y + 2, GRAPHIC_NAME_W, r.h - 4, preview->label, face, RGB_WHITE, false);
    if (current) {   /* a filled accent disc with a dark tick */
        int cx = rtl ? r.x + 14 : r.x + r.w - 16, cy = r.y + r.h / 2;
        for (int dy = -7; dy <= 7; dy++)
            for (int dx = -7; dx <= 7; dx++)
                if (dx * dx + dy * dy <= 50) fb_fill_rect(cx + dx, cy + dy, 1, 1, RGB_TEAL);
        for (int k = 0; k <= 6; k++) {
            if (k <= 3) fb_fill_rect(cx - 4 + k, cy - 1 + k, 2, 2, RGB_BG);
            fb_fill_rect(cx - 1 + k, cy + 2 - k, 2, 2, RGB_BG);
        }
    }
    fb_draw_rect(r.x, r.y, r.w, r.h, current ? RGB_TEAL : RGB_DIVIDER);
    if (current) fb_draw_rect(r.x + 1, r.y + 1, r.w - 2, r.h - 2, RGB_TEAL);
    if (down || focused) {
        fb_draw_rect(r.x - 2, r.y - 2, r.w + 4, r.h + 4, RGB_TEAL);
        fb_draw_rect(r.x - 3, r.y - 3, r.w + 6, r.h + 6, RGB_TEAL);
    }
}

/* A wallpaper as a portrait preview, its name under it; the one in use has the accent border */
static void draw_wallpaper_card(picker_rect_t r, int i, const font_aa_t *face, bool current, bool down, bool focused) {
    fb_fill_rect(r.x, r.y, r.w, r.h, down || current ? RGB_CARD_SEL : RGB_CARD);
    if (!blit_png_file(r.x, r.y, r.w, WALL_PREVIEW_H, s_walls[i].path))
        fb_fill_rect(r.x, r.y, r.w, WALL_PREVIEW_H, RGB_BG);
    ui_label(r.x + 2, r.y + WALL_PREVIEW_H, r.w - 4, r.h - WALL_PREVIEW_H, s_walls[i].name, face,
             current ? RGB_TEAL : RGB_WHITE, true);
    fb_draw_rect(r.x, r.y, r.w, r.h, current ? RGB_TEAL : RGB_DIVIDER);
    if (current) {
        fb_draw_rect(r.x + 1, r.y + 1, r.w - 2, r.h - 2, RGB_TEAL);
        fb_draw_rect(r.x + 2, r.y + 2, r.w - 4, r.h - 4, RGB_TEAL);
    }
    if (down || focused) {
        fb_draw_rect(r.x - 2, r.y - 2, r.w + 4, r.h + 4, RGB_TEAL);
        fb_draw_rect(r.x - 3, r.y - 3, r.w + 6, r.h + 6, RGB_TEAL);
    }
}

static void draw_switch(int x, int cy, bool on, bool rtl);

static void render_wallpaper_picker(void) {
    setting_heading(s_wall_all ? tr(STR_WALLPAPER) : g_theme.label);
    const font_aa_t *face = g_theme.font_main_base;
    for (int i = 0; i < s_wall_count; i++) {
        const font_aa_t *f = ui_label_face(WALL_W - 4, WALL_H - WALL_PREVIEW_H, s_walls[i].name, &g_font_main);
        if (i == 0 || (f && f->height < face->height)) face = f;
    }
    int cur = wallpaper_current_index(), off = list_scroll_offset();
    list_geom_t g;
    fb_clip_rows(SETTINGS_LIST_Y - 3, PICKER_BOTTOM);
    {   /* Wallpaper On/Off */
        picker_rect_t r = picker_rect(0);
        r.y -= off;
        bool rtl = remote_lang_is_rtl(), on = strcmp(g_theme.wallpaper, "none") != 0;
        setting_row(r.y, r.h, ui_local_focus() && g_selected_sub_item == 0, true);
        const font_aa_t *f = &g_font_main;
        const char *label = tr(STR_WALLPAPER);
        fb_draw_text_aa(rtl ? FB_WIDTH - 14 - fb_text_width_aa(label, f) : 14, r.y + (r.h - f->height) / 2, label, RGB_WHITE, f);
        draw_switch(rtl ? 14 : FB_WIDTH - 14 - 32, r.y + r.h / 2, on, rtl);
    }
    for (int k = 0; s_wall_all && k < s_wall_group_count; k++) {
        int y = s_wall_groups[k].y - off;
        if (y + WALL_HEADING_H <= SETTINGS_LIST_Y || y >= PICKER_BOTTOM) continue;
        ui_label(14, y, FB_WIDTH - 28, WALL_HEADING_H - 2, s_wall_groups[k].name, g_theme.font_main_base,
                 RGB_TEXT_MUTED, false);
    }
    for (int i = 0; i < s_wall_count; i++) {
        picker_rect_t r = s_walls[i].r;
        r.y -= off;
        if (r.y + r.h + 3 <= SETTINGS_LIST_Y || r.y - 3 >= PICKER_BOTTOM) continue;
        draw_wallpaper_card(r, i, face, i == cur, ui_pressed(r.x, r.y, r.w, r.h),
                            ui_local_focus() && i + 1 == g_selected_sub_item);
    }
    fb_clip_reset();
    if (settings_picker_geometry(&g)) render_scroll_thumb(&g, off);
}

static void render_theme_picker(void) {
    if (s_pick == THEME_PICK_WALLPAPER) { render_wallpaper_picker(); return; }
    remote_str_id_t heading = s_pick == THEME_PICK_DAY ? STR_THEME_DAY : s_pick == THEME_PICK_NIGHT ? STR_THEME_NIGHT :
                              s_pick == THEME_PICK_GRAPHIC ? STR_GRAPHIC_THEMES : STR_COLOUR_THEMES;
    setting_heading(tr(heading));
    /* One face for every name in the picker, the largest that fits all of them (in a half-width
       swatch, or beside a graphic theme's tile), so the names never change size */
    const font_aa_t *face = &g_font_title;
    int name_w = picker_graphic() ? GRAPHIC_NAME_W : FB_WIDTH / 2 - 12 - 8;
    int name_h = picker_graphic() ? GRAPHIC_H - 4 : SWATCH_H - 18;
    for (int i = 0; i < s_preview_count; i++) {
        const font_aa_t *f = ui_label_face(name_w, name_h, s_previews[i].label, &g_font_title);
        if (f && f->height < face->height) face = f;
    }
    list_geom_t g;
    int off = list_scroll_offset();
    fb_clip_rows(SETTINGS_LIST_Y - 3, PICKER_BOTTOM);   /* 3 px above keeps the top focus ring */
    for (int i = 0; i < s_preview_count; i++) {
        picker_rect_t r = picker_rect(i);
        r.y -= off;
        if (r.y + r.h + 3 <= SETTINGS_LIST_Y || r.y - 3 >= PICKER_BOTTOM) continue;
        bool current = !strcmp(s_previews[i].name, picker_current());
        bool down = ui_pressed(r.x, r.y, r.w, r.h);
        bool focused = ui_local_focus() && i == g_selected_sub_item;
        if (picker_graphic()) draw_graphic_row(r, &s_previews[i], face, current, down, focused);
        else draw_swatch(r, &s_previews[i], face, current, down, focused);
    }
    fb_clip_reset();
    if (settings_picker_geometry(&g)) render_scroll_thumb(&g, off);
}

/* These are readouts of the same full-width tap targets. Only a genuine
 * two-state preference gets a switch. Timeouts, Night mode, haptic length
 * and other cycling values keep their labels. */
typedef enum { VALUE, SWITCH_OFF, SWITCH_ON, BRIGHTNESS, SUBPAGE } setting_control_t;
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
    int card_h = settings_list_height(page, count);
    bool rtl = remote_lang_is_rtl();
    bool glass = g_theme.glass_controls;

    for (int i = 0; i < count; i++) {
        int y = settings_list_y(page, i, card_h);
        int cy = y + card_h / 2;
        if (i && settings_group(page, i) != settings_group(page, i - 1))
            fb_fill_rect(14, y - SETTINGS_GROUP_GAP / 2 - 1, FB_WIDTH - 28, 1, RGB_DIVIDER);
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
    if (g_theme.glass_controls) {
        ui_key(8, y, FB_WIDTH - 16, h, i == g_selected_sub_item && ui_local_focus(),
               ui_pressed(0, y, FB_WIDTH, h));
    } else setting_row(y, h, i == g_selected_sub_item && ui_local_focus(), i == 1);
}

/* Keep a warning to four short lines. Use the largest face that fits the
 * entire message, so changing the text size cannot hide a consequence. */
static void settings_message(const char *title, const char *a, const char *b,
                             const char *c, const char *d, uint16_t tone) {
    setting_heading(title);
    const char *lines[] = {a, b, c, d};
    const font_aa_t *font = &g_font_main;
    for (int i = 0; i < 4; i++)
        if (fb_text_width_aa(lines[i], font) > FB_WIDTH - 28 || font->height > 23)
            font = g_theme.font_main_base;
    for (int i = 0; i < 4; i++) {
        int y = SETTINGS_LIST_Y + 7 + i * 26 + (26 - font->height) / 2 + (i >= 2 ? 12 : 0);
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
                     tr(STR_DETAIL_DEVICE_REBOOTS_IN_A_FEW_SECONDS), RGB_TEXT_MUTED);
    settings_decision(tr(STR_REBOOT_REMOTE_NOW), RGB_TEAL);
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
            const char *labels[7] = { tr(STR_CONFIRM_SWITCH), tr(STR_LANGUAGE), tr(STR_SYNC_CONFIG_HUB), tr(STR_ACTIVITY_ORDER), tr(STR_NUMPAD_ENABLE), tr(STR_ROW_SIZE),
                                      tr(STR_BREADCRUMBS) };
            const char *row_val = (g_row_size == ROW_SIZE_LARGE) ? tr(STR_FONT_LARGE)
                                : (g_row_size == ROW_SIZE_XLARGE ? tr(STR_FONT_XLARGE) : tr(STR_FONT_NORMAL));
            char values[7][32];
            snprintf(values[0], sizeof(values[0]), "%s", g_confirm_activity ? tr(STR_CONFIRM_PROMPT) : tr(STR_CONFIRM_INSTANT));
            snprintf(values[1], sizeof(values[0]), "%s", remote_lang_name(g_language));
            snprintf(values[2], sizeof(values[0]), "v%d %s", g_config_version, g_update_config_available ? "NEW" : "OK");
            snprintf(values[3], sizeof(values[0]), "%s", g_activity_order == ACTIVITY_ORDER_MOST_USED ? tr(STR_DETAIL_MOST_USED) : tr(STR_DETAIL_YOURS));
            snprintf(values[4], sizeof(values[0]), "%s", g_numpad_enabled ? tr(STR_DETAIL_ON) : tr(STR_DETAIL_OFF));
            snprintf(values[5], sizeof(values[0]), "%s", row_val);
            snprintf(values[6], sizeof(values[0]), "%s", g_breadcrumbs ? tr(STR_DETAIL_ON) : tr(STR_DETAIL_OFF));
            uint16_t cols[7] = {
                g_confirm_activity ? RGB_GREEN : RGB_TEXT_MUTED,
                RGB_TEAL,
                g_update_config_available ? RGB_YELLOW : RGB_TEAL,
                RGB_TEAL,
                g_numpad_enabled ? RGB_GREEN : RGB_RED,
                RGB_TEAL,
                g_breadcrumbs ? RGB_GREEN : RGB_RED
            };
            static const setting_icon_t icons[7] = {
                { NULL, "settings/checkmark" },
                { "settings/language", "footer/settings" },
                { "settings/sync", "footer/devices" },
                { "settings/order", "footer/menu" },
                { "settings/keypad", "footer/menu" },
                { NULL, "footer/menu" },
                { NULL, "settings/checkmark" },
            };
            const setting_control_t controls[7] = {
                [4] = toggle(g_numpad_enabled), [6] = toggle(g_breadcrumbs)
            };
            render_settings_items(page, selected, tr(STR_CAT_CONFIG), 7, labels, values, cols, icons, controls);
            break;
        }
        case SETTINGS_VIEW_THEME_PICKER:
            render_theme_picker();
            break;
        case SETTINGS_VIEW_THEME_SCHEDULE: {   /* Display > Themes */
            const char *labels[SETTINGS_THEME_COUNT] = { tr(STR_WALLPAPER), tr(STR_COLOUR_THEMES),
                tr(STR_GRAPHIC_THEMES), tr(STR_THEME_SCHEDULE), tr(STR_ICON_PRIORITY), tr(STR_TILE_HIGHLIGHT),
                tr(STR_ACTIVE_LABEL) };
            char values[SETTINGS_THEME_COUNT][32] = {{0}};
            /* The row of the current theme's kind shows its name */
            fb_fit_text_aa(values[g_theme.textured_grid ? SETTINGS_GRAPHIC : SETTINGS_COLOUR], 32, g_theme.label,
                           g_theme.glass_controls ? g_theme.font_main_base : &g_font_main, 85);
            /* Wallpaper: the name of the one in use when it is one of the theme's own */
            int wall = theme_wallpaper_current();
            if (wall >= 0)
                fb_fit_text_aa(values[SETTINGS_WALLPAPER], 32, g_theme.wallpapers[wall].name,
                               g_theme.glass_controls ? g_theme.font_main_base : &g_font_main, 85);
            snprintf(values[SETTINGS_SCHEDULE], sizeof(values[0]), "%s", tr(g_theme_auto ? STR_THEME_ON : STR_THEME_OFF));
            schedule_label(values[SETTINGS_ICON_PRIORITY],
                           tr(g_prefer_theme_icons ? STR_ICON_THEME : STR_ICON_SYNCED));
            static const remote_str_id_t highlights[TILE_HIGHLIGHT_COUNT] = { STR_ICON_THEME, STR_HIGHLIGHT_GLOW };
            schedule_label(values[SETTINGS_TILE_HIGHLIGHT], tr(highlights[g_tile_highlight]));
            snprintf(values[SETTINGS_ACTIVE_LABEL], sizeof(values[0]), "%s", tr(g_show_active_label ? STR_DETAIL_ON : STR_DETAIL_OFF));
            static const setting_icon_t icons[SETTINGS_THEME_COUNT] = {
                { NULL, "hue/brightness" }, { "settings/theme", "hue/color" }, { "settings/theme", "hue/color" },
                { "settings/sunrise", "clock_small" }, { NULL, "footer/menu" }, { NULL, "hue/brightness" },
                { NULL, "settings/checkmark" }
            };
            const setting_control_t controls[SETTINGS_THEME_COUNT] = {
                [SETTINGS_COLOUR] = SUBPAGE, [SETTINGS_GRAPHIC] = SUBPAGE,
                [SETTINGS_WALLPAPER] = SUBPAGE, [SETTINGS_SCHEDULE] = SUBPAGE,
                [SETTINGS_ACTIVE_LABEL] = toggle(g_show_active_label)
            };
            render_settings_items(page, selected, tr(STR_DISPLAY_THEME), SETTINGS_THEME_COUNT, labels, values, NULL,
                                  g_theme.glass_controls ? icons : NULL, controls);
            break;
        }
        case SETTINGS_VIEW_THEME_TIMES: {     /* Themes > Theme schedule */
            const char *labels[SETTINGS_TIMES_COUNT] = { tr(STR_THEME_AUTO), tr(STR_THEME_DAY), tr(STR_THEME_NIGHT),
                tr(STR_NIGHT_START), tr(STR_NIGHT_END) };
            char values[SETTINGS_TIMES_COUNT][32] = {{0}};
            snprintf(values[SETTINGS_AUTO], sizeof(values[0]), "%s", tr(g_theme_auto ? STR_THEME_ON : STR_THEME_OFF));
            schedule_label(values[SETTINGS_DAY], g_theme_day);
            schedule_label(values[SETTINGS_NIGHT], g_theme_night);
            format_hour(g_night_start_hour, values[SETTINGS_NIGHT_START], sizeof(values[0]));
            format_hour(g_night_end_hour, values[SETTINGS_NIGHT_END], sizeof(values[0]));
            static const setting_icon_t icons[SETTINGS_TIMES_COUNT] = {
                { "settings/sync", "footer/settings" }, { NULL, "hue/brightness" }, { NULL, "clock_small" },
                { "settings/lights", "juniperHomeAutomation/lamp_on" }, { "settings/sunrise", "clock_small" }
            };
            const setting_control_t controls[SETTINGS_TIMES_COUNT] = {
                [SETTINGS_AUTO] = toggle(g_theme_auto), [SETTINGS_DAY] = SUBPAGE, [SETTINGS_NIGHT] = SUBPAGE
            };
            render_settings_items(page, selected, tr(STR_THEME_SCHEDULE), SETTINGS_TIMES_COUNT, labels, values, NULL,
                                  g_theme.glass_controls ? icons : NULL, controls);
            break;
        }
        case SETTINGS_VIEW_DISPLAY: {
            const char *labels[SETTINGS_DISPLAY_COUNT] = {
                tr(STR_DISPLAY_BRIGHTNESS), tr(STR_DISPLAY_TIMEOUT), tr(STR_BTN_BACKLIGHT),
                tr(STR_FONT_SIZE), tr(STR_HOME_LAYOUT), tr(STR_DISPLAY_THEME), tr(STR_SNAP_ROWS)
            };
            const char *const layouts[HOME_LAYOUT_COUNT] = {
                tr(STR_DETAIL_THEME), tr(STR_DETAIL_LIST), tr(STR_DETAIL_GRID), tr(STR_DETAIL_CAROUSEL)
            };
            const char *font_val = (g_font_size == RF_FONT_LARGE) ? tr(STR_FONT_LARGE)
                                 : (g_font_size == RF_FONT_XLARGE ? tr(STR_FONT_XLARGE) : tr(STR_FONT_NORMAL));
            char values[SETTINGS_DISPLAY_COUNT][32];
            snprintf(values[SETTINGS_DISPLAY_BRIGHTNESS], sizeof(values[0]), tr(STR_DETAIL_FORMAT_LVL_D), g_brightness_val);
            snprintf(values[SETTINGS_DISPLAY_TIMEOUT], sizeof(values[0]), tr(STR_DETAIL_FORMAT_DS), g_timeout_seconds);
            snprintf(values[SETTINGS_DISPLAY_KEYS], sizeof(values[0]), "%s", g_btn_backlight_mode == 0 ?
                     tr(STR_DETAIL_OFF) : (g_btn_backlight_mode == 1 ? tr(STR_DETAIL_ON) : tr(STR_DETAIL_NIGHT)));
            snprintf(values[SETTINGS_DISPLAY_FONT], sizeof(values[0]), "%s", font_val);
            snprintf(values[SETTINGS_DISPLAY_LAYOUT], sizeof(values[0]), "%s", layouts[g_home_layout]);
            snprintf(values[SETTINGS_DISPLAY_THEME], sizeof(values[0]), "%s", g_theme.label);
            snprintf(values[SETTINGS_DISPLAY_SNAP_ROWS], sizeof(values[0]), "%s",
                     g_snap_rows ? tr(STR_DETAIL_ON) : tr(STR_DETAIL_OFF));
            uint16_t cols[SETTINGS_DISPLAY_COUNT] = {
                RGB_TEAL, RGB_TEAL, g_btn_backlight_mode == 0 ? RGB_TEXT_MUTED :
                    (g_btn_backlight_mode == 1 ? RGB_TEAL : RGB_YELLOW),
                RGB_TEAL, RGB_TEAL, RGB_TEAL,
                g_snap_rows ? RGB_GREEN : RGB_TEAL
            };
            static const setting_icon_t icons[SETTINGS_DISPLAY_COUNT] = {
                { NULL, "hue/brightness" },
                { NULL, "commands/145" },
                { "settings/lights", "juniperHomeAutomation/lamp_on" },
                { "settings/type", "footer/settings" },
                { NULL, "footer/menu" },
                { "settings/theme", "hue/color" },
                { NULL, "footer/menu" },
            };
            const setting_control_t controls[SETTINGS_DISPLAY_COUNT] = {
                [SETTINGS_DISPLAY_BRIGHTNESS] = BRIGHTNESS, [SETTINGS_DISPLAY_THEME] = SUBPAGE,
                [SETTINGS_DISPLAY_SNAP_ROWS] = toggle(g_snap_rows)
            };
            render_settings_items(page, selected, tr(STR_CAT_DISPLAY), SETTINGS_DISPLAY_COUNT, labels, values, cols, icons, controls);
            break;
        }
        case SETTINGS_VIEW_TOUCH: {
            const char *labels[7] = { tr(STR_TOUCHSCREEN), tr(STR_CAP_BUTTONS), tr(STR_TOUCH_SENSITIVITY), tr(STR_PHYSICAL_NAV),
                                      tr(STR_HAPTIC_FEEDBACK), tr(STR_HOME_KEY), tr(STR_SWIPE_PAGES) };
            char values[7][32];
            snprintf(values[0], sizeof(values[0]), "%s", g_touch_enabled ? tr(STR_DETAIL_ON) : tr(STR_DETAIL_OFF));
            snprintf(values[1], sizeof(values[1]), "%s", g_cap_buttons_enabled ? tr(STR_DETAIL_ON) : tr(STR_DETAIL_OFF));
            const char *sens_names[] = { "", tr(STR_DETAIL_LOW), tr(STR_DETAIL_NORMAL), tr(STR_DETAIL_HIGH) };
            int s_idx = (g_touch_sensitivity >= 1 && g_touch_sensitivity <= 3) ? g_touch_sensitivity : 2;
            snprintf(values[2], sizeof(values[2]), "%s", sens_names[s_idx]);
            snprintf(values[3], sizeof(values[3]), "%s", g_physical_nav_enabled ? tr(STR_DETAIL_ON) : tr(STR_DETAIL_OFF));
            if (g_haptic_ms > 0) snprintf(values[4], sizeof(values[4]), "%d ms", g_haptic_ms);
            else snprintf(values[4], sizeof(values[4]), "%s", tr(STR_DETAIL_FORMAT_OFF));
            snprintf(values[5], sizeof(values[5]), "%s", tr(home_opens_activities() ? STR_ACTIVITIES : STR_DEVICES));
            snprintf(values[6], sizeof(values[6]), "%s", tr(g_swipe_all_pages ? STR_SWIPE_ALL : STR_SWIPE_ACTIVITY));
            uint16_t cols[7] = {
                g_touch_enabled ? RGB_GREEN : RGB_RED,
                g_cap_buttons_enabled ? RGB_GREEN : RGB_RED,
                RGB_TEAL,
                g_physical_nav_enabled ? RGB_GREEN : RGB_RED,
                g_haptic_ms > 0 ? RGB_GREEN : RGB_RED, RGB_TEAL, RGB_TEAL
            };
            static const setting_icon_t icons[7] = {
                { NULL, "gesture/hint" },
                { "settings/softkeys", "footer/devices" },
                { NULL, "gesture/gesturehand" },
                { "settings/dpad", "edit/arrow" },
                { "settings/vibration", "footer/gesture_cue" },
                { "controls/home", "footer/wiihome" },
                { "settings/order", "edit/arrow" },
            };
            const setting_control_t controls[7] = {
                [0] = toggle(g_touch_enabled), [1] = toggle(g_cap_buttons_enabled), [3] = toggle(g_physical_nav_enabled)
            };
            render_settings_items(page, selected, tr(STR_CAT_TOUCH), 7, labels, values, cols, icons, controls);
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
            const remote_str_id_t modes[] = { STR_BATTERY_ICON, STR_BATTERY_PERCENT };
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
                tr(STR_RF_PAIRING_LINK), tr(STR_DEBUG_LOGGING), tr(STR_CLOCK_FORMAT),
                tr(STR_REBOOT_REMOTE), tr(STR_FACTORY_RESET)
            };
            char values[SETTINGS_SYSTEM_COUNT][32] = {{0}};
            snprintf(values[SETTINGS_SYSTEM_HUB], sizeof(values[0]), "%s", tr(g_rf_link_connected ? STR_DETAIL_LINKED : STR_DETAIL_OPEN));
            snprintf(values[SETTINGS_SYSTEM_DEBUG], sizeof(values[0]), "%s", tr(g_debug_logging ? STR_DETAIL_ON : STR_DETAIL_OFF));
            snprintf(values[SETTINGS_SYSTEM_CLOCK], sizeof(values[0]), "%s", g_clock_format == CLOCK_FORMAT_12H ? "12h" : "24h");
            uint16_t cols[SETTINGS_SYSTEM_COUNT] = {
                g_rf_link_connected ? RGB_TEAL : RGB_YELLOW,
                g_debug_logging ? RGB_TEAL : RGB_TEXT_MUTED, RGB_TEAL, RGB_TEAL, RGB_RED
            };
            static const setting_icon_t icons[SETTINGS_SYSTEM_COUNT] = {
                { NULL, "pairing/connectHub" },
                { "settings/log", "header/charging" },
                { NULL, "commands/145" },
                { NULL, "home/power_icon" },
                { "settings/restore", "footer/close" },
            };
            const setting_control_t controls[SETTINGS_SYSTEM_COUNT] = {
                SUBPAGE, toggle(g_debug_logging), VALUE, SUBPAGE, SUBPAGE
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
        case SETTINGS_VIEW_SUSPEND:
            render_settings_suspend();
            break;
        case SETTINGS_VIEW_FACTORY_RESET:
            render_settings_factory_reset();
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
        case SETTINGS_VIEW_THEME_PICKER:
            *row = settings_theme_picker_row();
            return s_pick == THEME_PICK_DAY || s_pick == THEME_PICK_NIGHT ? SETTINGS_VIEW_THEME_TIMES
                                                                          : SETTINGS_VIEW_THEME_SCHEDULE;
        case SETTINGS_VIEW_THEME_TIMES:
            *row = SETTINGS_SCHEDULE;
            return SETTINGS_VIEW_THEME_SCHEDULE;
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
