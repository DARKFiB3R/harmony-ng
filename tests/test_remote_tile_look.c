/*
 * test_remote_tile_look.c - a theme's own tile per grid size and the title in the status bar.
 *
 *  1. grid/tile_<C>x<R>.png is drawn unscaled at the size the documentation gives, the other sizes
 *     use grid/tile.png; the running activity gets its size's overlay.
 *  2. "grid_tiles" places the icon, bad values fall back, and a size without an entry keeps the
 *     standard placement and pitch.
 *  3. No part of the next row shows between the last whole row and the footer.
 *  4. "header": "title_left": on a Settings subpage the title goes back, elsewhere it does nothing.
 */
#define _GNU_SOURCE
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "remote/remote_config.h"
#include "remote/remote_fb.h"
#include "remote/remote_input.h"
#include "remote/remote_state.h"
#include "remote/remote_theme.h"
#include "remote/remote_ui.h"
#include "remote/remote_ui_scroll.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../tools/remote_render/stb_image_write.h"

enum { RED = 0xf800, GREEN = 0x07e0, BLUE = 0x001f };
static char s_dir[128];

static void write_theme(const char *json) {
    char path[256];
    snprintf(path, sizeof(path), "%s/theme.json", s_dir);
    FILE *f = fopen(path, "w");
    assert(f && fputs(json, f) >= 0 && fclose(f) == 0);
    theme_load("test-look");
    build_activity_list();
}

/* One colour, opaque; with a hole, only its outermost pixels */
static void write_png(const char *name, int w, int h, int channel, bool hole) {
    char path[256];
    snprintf(path, sizeof(path), "%s/%s", s_dir, name);
    unsigned char *px = calloc((size_t)w * h, 4);
    assert(px);
    for (int i = 0; i < w * h; i++) {
        int x = i % w, y = i / w;
        px[i * 4 + channel] = 255;
        px[i * 4 + 3] = !hole || !x || !y || x == w - 1 || y == h - 1 ? 255 : 0;
    }
    assert(stbi_write_png(path, w, h, 4, px, w * 4));
    free(px);
}

static uint16_t pixel(int x, int y) { return g_backbuffer[y * FB_WIDTH + x]; }

static void draw(int grid) {
    g_home_grid = grid;
    list_scroll_to(0);
    render_frame();
}

#define BASE "\"layout\":\"grid\",\"wallpaper\":\"none\",\"navigation\":\"footer\",\"grid_style\":\"textured\""

static void check_sizes(void) {
    static const struct { int grid, cols, rows, w, h; } sizes[] = {
        { RF_GRID_1X2, 1, 2, 228, 123 }, { RF_GRID_1X3, 1, 3, 228, 80 },
        { RF_GRID_2X3, 2, 3, 112, 80 }, { RF_GRID_3X5, 3, 5, 73, 46 },
    };
    write_png("grid/tile.png", 112, 86, 2, false);
    for (size_t i = 0; i < 4; i++) {
        char name[64];
        snprintf(name, sizeof(name), "grid/tile_%dx%d.png", sizes[i].cols, sizes[i].rows);
        write_png(name, sizes[i].w, sizes[i].h, 1, false);
        snprintf(name, sizeof(name), "grid/tile_%dx%d_active_overlay.png", sizes[i].cols, sizes[i].rows);
        write_png(name, sizes[i].w, sizes[i].h, 0, true);
    }
    write_theme("{" BASE ",\"grid_tiles\":{\"1x2\":{\"icon\":20},\"1x3\":{\"icon\":20},"
                "\"2x3\":{\"icon\":20},\"3x5\":{\"icon\":20,\"label\":false}}}");
    for (size_t i = 0; i < 4; i++) {
        int x, y, w, h;
        strcpy(g_active_activity_id, "1");
        draw(sizes[i].grid);
        activity_slot_rect(0, &x, &y, &w, &h);
        assert(w == sizes[i].w && h == sizes[i].h);
        /* A one pixel edge stays one pixel, in the pure colour: the art is not scaled */
        assert(pixel(x, y) == RED && pixel(x + w - 1, y + h - 1) == RED);
        assert(pixel(x + 1, y + 1) == GREEN && pixel(x + w - 2, y + h - 2) == GREEN);
        /* Nothing of the next row between the last whole row and the footer, more activities follow */
        activity_slot_rect(sizes[i].cols * sizes[i].rows - 1, &x, &y, &w, &h);
        assert(pixel(x + w / 2, y + h - 1) == GREEN);
        for (int below = y + h; below < STOCK_FOOTER_Y; below++) assert(pixel(x + w / 2, below) == g_theme.pal.bg);
        assert(pixel(x + w / 2, STOCK_FOOTER_Y + 1) == g_theme.pal.header);
    }
    g_active_activity_id[0] = '\0';
    draw(RF_GRID_2X2); /* no art of its own */
    int x, y, w, h;
    activity_slot_rect(0, &x, &y, &w, &h);
    assert(pixel(x + 3, y + 3) == BLUE);
}

static void check_placement(void) {
    int cx, cy, size, x, y, w, h;
    write_theme("{" BASE ",\"grid_tiles\":{\"1x3\":{\"icon\":40,\"pad\":20},\"3x5\":{\"icon\":30,\"label\":false},"
                "\"2x3\":{\"icon\":4},\"1x2\":{\"icon\":\"60\"},\"2x2\":{\"icon\":40,\"gap\":99,\"font\":\"none\"},"
                "\"3x9\":{\"icon\":40}}}");
    draw(RF_GRID_1X3);
    activity_slot_rect(0, &x, &y, &w, &h);
    assert(home_icon_origin("1", &cx, &cy, &size) && size == 40 && cx == x + 20 + 20 && cy == y + h / 2);
    draw(RF_GRID_3X5);
    activity_slot_rect(0, &x, &y, &w, &h);
    assert(home_icon_origin("1", &cx, &cy, &size) && size == 30 && abs(cx - x - w / 2) <= 1 && abs(cy - y - h / 2) <= 1);
    assert(!theme_grid_tile(2, 3) && !theme_grid_tile(1, 2) && !theme_grid_tile(3, 9) && !theme_grid_tile(0, 0));
    assert(theme_grid_tile(2, 2)->gap == 3 && theme_grid_tile_font(theme_grid_tile(2, 2)));

    /* Without an entry the standard pitch, with the last gap behind the footer line */
    g_home_grid = RF_GRID_2X3;
    assert(home_grid_pitch() == (STOCK_FOOTER_Y - UI_CONTENT_Y + ACT_CARD_GAP) / 3);
    g_home_grid = RF_GRID_1X3;
    assert(home_grid_pitch() == (STOCK_FOOTER_Y - UI_CONTENT_Y) / 3);
    /* The user's own adjustments win */
    g_home_grid = RF_GRID_3X5;
    g_tile_style = 1u << 26;
    assert(home_icon_origin("1", &cx, &cy, &size));
    draw(RF_GRID_3X5);
    g_tile_style = 0;

    write_theme("{\"layout\":\"grid\",\"grid_tiles\":{\"2x3\":{\"icon\":40}}}"); /* not a textured theme */
    assert(!theme_grid_tile(2, 3) && !g_theme.grid_art && !g_theme.title_left);
}

static void tap(int x, int y) {
    g_touch_down_x = x;
    g_touch_down_y = y;
    handle_screen_touch_tap(x, y);
}

static void check_title(void) {
    for (int footer = 0; footer <= 1; footer++) {
        write_theme(footer ? "{\"header\":\"title_left\",\"navigation\":\"footer\"}" : "{\"header\":\"title_left\"}");
        assert(g_theme.title_left && g_theme.footer_navigation == footer);
        g_current_view = VIEW_SETTINGS;
        g_settings_subview = SETTINGS_VIEW_DISPLAY;
        assert(ui_footer_visible() == footer);
        render_frame();
        assert(pixel(1, 1) == g_theme.pal.status_bg && pixel(1, HDR_BAR_H - 1) == g_theme.pal.divider);
        tap(12, 15);
        assert(g_current_view == VIEW_SETTINGS && g_settings_subview == SETTINGS_VIEW_CATEGORIES);
        assert(!g_menu_open && !g_link_panel_open);

        g_current_view = VIEW_ACTIVITIES;
        render_frame();
        tap(60, 15); /* the title */
        assert(g_current_view == VIEW_ACTIVITIES && !g_menu_open && !g_link_panel_open);
        header_layout_t l;
        header_layout(&l);
        assert(l.link_x < l.battery_x && ui_header_title_end(&l) > HDR_GEAR_W + 60);
        tap(l.link_x + l.link_w / 2, 15); /* the signal bars still open the connection panel */
        assert(g_link_panel_open);
        g_link_panel_open = false;
    }
    write_theme("{\"header\":\"centred\"}");
    assert(!g_theme.title_left && settings_top() == SETTINGS_LIST_Y && settings_bottom() == FB_HEIGHT);
}

int main(void) {
    char root[] = "/tmp/hng-tile-look-XXXXXX", path[256];
    static const char *const dirs[] = { "/data", "/data/themes", "/data/themes/test-look", "/data/themes/test-look/grid" };
    assert(mkdtemp(root));
    g_fs_root = root;
    for (size_t i = 0; i < 4; i++) {
        snprintf(path, sizeof(path), "%s%s", root, dirs[i]);
        assert(mkdir(path, 0700) == 0);
    }
    snprintf(s_dir, sizeof(s_dir), "%s%s", root, dirs[2]);

    g_current_view = VIEW_ACTIVITIES;
    g_home_layout = HOME_LAYOUT_GRID;
    g_pairing_state = 2;
    g_has_hub_config = g_initial_sync_received = g_touch_enabled = true;
    g_key_hint_pending = false;
    g_font_size = RF_FONT_NORMAL;
    g_confirm_pending_idx = -1;
    g_rf_activity_count = 18;
    for (int i = 0; i < 18; i++) {
        snprintf(g_rf_activities[i].id, sizeof(g_rf_activities[i].id), "%d", i + 1);
        snprintf(g_rf_activities[i].name, sizeof(g_rf_activities[i].name), "A");
    }
    check_sizes();
    check_placement();
    check_title();

    snprintf(path, sizeof(path), "rm -rf -- '%s'", root);
    assert(system(path) == 0);
    puts("PASS: tile art and placement per grid size, no partial row above the footer, title in the status bar");
    return 0;
}
