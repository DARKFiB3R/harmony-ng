/*
 * test_remote_running_glow.c - The running activity and the key focus on a textured grid tile are
 * drawn from the tile art's outline, so any art gets them, with or without bright lines: the
 * outline repainted in the running colour and a soft glow falling inward from it. A theme's own
 * tile_active_overlay.png marks the running tile instead, unless Tile highlight is set to Glow. The running colour is green when key focus is shown (Physical Nav, or
 * touch off), so it can't be mistaken for the teal focus, and the theme accent otherwise.
 * Writes a 112x86 tile of dark art (no bright lines) inside a transparent 4 px margin, and checks
 * the outline and glow masks, the tint and both modes.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/stat.h>

#include "remote/remote_state.h"
#include "remote/remote_fb.h"
#include "remote/remote_ui.h"

#define TW 112
#define TH 86
#define M 4 /* the tile art's transparent margin */

static uint32_t crc32_of(const uint8_t *p, size_t n, uint32_t crc) {
    crc = ~crc;
    for (size_t i = 0; i < n; i++) {
        crc ^= p[i];
        for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static void put32(FILE *f, uint32_t v) {
    uint8_t b[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v};
    fwrite(b, 1, 4, f);
}

static void chunk(FILE *f, const char *type, const uint8_t *data, size_t n) {
    put32(f, (uint32_t)n);
    fwrite(type, 1, 4, f);
    if (n) fwrite(data, 1, n, f);
    put32(f, crc32_of(data, n, crc32_of((const uint8_t *)type, 4, 0)));
}

/* A grey + alpha tile: dark art (0x30, no bright lines) inside a transparent M px margin, stored
   deflate */
static int write_tile(const char *path) {
    size_t raw_len = (size_t)(TW * 2 + 1) * TH;
    uint8_t raw[(TW * 2 + 1) * TH];
    memset(raw, 0, sizeof(raw));
    for (int y = 0; y < TH; y++)
        for (int x = 0; x < TW; x++) {
            int inside = x >= M && y >= M && x < TW - M && y < TH - M;
            raw[y * (TW * 2 + 1) + 1 + x * 2] = 0x30;
            raw[y * (TW * 2 + 1) + 2 + x * 2] = inside ? 0xFF : 0x00;
        }
    uint8_t z[2 + sizeof(raw) + 5 + 4], *o = z;
    *o++ = 0x78; *o++ = 0x01;
    uint16_t n = (uint16_t)raw_len;
    *o++ = 1; *o++ = (uint8_t)n; *o++ = (uint8_t)(n >> 8); *o++ = (uint8_t)~n; *o++ = (uint8_t)(~n >> 8);
    memcpy(o, raw, raw_len);
    o += raw_len;
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < raw_len; i++) { a = (a + raw[i]) % 65521; b = (b + a) % 65521; }
    uint32_t adler = (b << 16) | a;
    *o++ = (uint8_t)(adler >> 24); *o++ = (uint8_t)(adler >> 16); *o++ = (uint8_t)(adler >> 8); *o++ = (uint8_t)adler;
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    uint8_t ihdr[13] = {0, 0, 0, TW, 0, 0, 0, TH, 8, 4, 0, 0, 0}; /* grey + alpha */
    chunk(f, "IHDR", ihdr, sizeof(ihdr));
    chunk(f, "IDAT", z, (size_t)(o - z));
    chunk(f, "IEND", NULL, 0);
    fclose(f);
    return 0;
}

static int r8(uint16_t c) { return ((c >> 11) & 31) * 255 / 31; }
static int g8(uint16_t c) { return ((c >> 5) & 63) * 255 / 63; }
static int b8(uint16_t c) { return (c & 31) * 255 / 31; }

static int fail = 0;
#define CHECK(cond, ...) do { if (!(cond)) { printf("[-] test_remote_running_glow: " __VA_ARGS__); printf("\n"); fail = 1; } } while (0)

int main(void) {
    char dir[64], grid[96], tile[128], overlay[128];
    snprintf(dir, sizeof(dir), "/tmp/remote_running_glow_%d", (int)getpid());
    snprintf(grid, sizeof(grid), "%s/grid", dir);
    snprintf(tile, sizeof(tile), "%s/tile.png", grid);
    snprintf(overlay, sizeof(overlay), "%s/tile_active_overlay.png", grid);
    mkdir(dir, 0755);
    mkdir(grid, 0755);
    if (write_tile(tile) != 0 || write_tile(overlay) != 0) {
        printf("[-] test_remote_running_glow: cannot write the test tile\n");
        return 1;
    }

    /* The outline mask: the art's first opaque pixel on each side, 1 px wide, and nothing else */
    const unsigned char *lines = fb_png_line_mask(tile, TW, TH);
    CHECK(lines, "no outline mask for dark art without bright lines");
    if (lines) {
        CHECK(lines[40 * TW + M] == 255 && lines[M * TW + 56] == 255 && lines[40 * TW + TW - M - 1] == 255,
              "the art's outline is not in the outline mask");
        CHECK(lines[40 * TW + M - 1] == 0, "the transparent margin is in the outline mask");
        CHECK(lines[40 * TW + M + 1] == 0 && lines[43 * TW + 56] == 0, "the inside is in the outline mask");
    }
    /* The glow: strongest at the outline, fading inward, none in the middle or the margin */
    const unsigned char *glow = fb_png_glow_mask(tile, TW, TH);
    CHECK(glow, "no glow mask for dark art without bright lines");
    if (glow) {
        CHECK(glow[40 * TW + M] > 140, "the glow is weak at the outline (%d)", glow[40 * TW + M]); /* 158: strongest there */
        CHECK(glow[40 * TW + M] > glow[40 * TW + M + 6] && glow[40 * TW + M + 6] > glow[40 * TW + M + 12],
              "the glow does not fade inward (%d, %d, %d)", glow[40 * TW + M], glow[40 * TW + M + 6], glow[40 * TW + M + 12]);
        CHECK(glow[43 * TW + 56] == 0, "the middle of the tile glows (%d)", glow[43 * TW + 56]);
        CHECK(glow[40 * TW + 1] == 0, "the transparent margin glows (%d)", glow[40 * TW + 1]);
    }

    /* The tint repaints masked pixels in the colour at their brightness; the rest is untouched */
    const uint16_t grey = 0xE71C, green = 0x370A;
    fb_clip_reset();
    for (int j = 0; j < TH; j++)
        for (int i = 0; i < TW; i++) g_backbuffer[j * FB_WIDTH + i] = grey;
    fb_tint_mask(0, 0, TW, TH, lines, green);
    uint16_t edge = g_backbuffer[40 * FB_WIDTH + M];
    CHECK(g8(edge) > 200 && r8(edge) < 80 && b8(edge) < 110, "a tinted outline pixel is not green (%04x)", edge);
    CHECK(g_backbuffer[43 * FB_WIDTH + 56] == grey, "the tint reached the tile's inside");

    /* Two activities on a textured grid; the first runs, the second has the selection */
    snprintf(g_theme.dir, sizeof(g_theme.dir), "%s", dir);
    g_theme.textured_grid = true;
    g_theme.grid_active_overlay = false; /* no overlay image needed */
    g_theme.footer_navigation = false;
    g_has_wallpaper = false;
    g_home_layout = HOME_LAYOUT_GRID;
    g_activity_count = 2;
    snprintf(g_activities[0].id, sizeof(g_activities[0].id), "1");
    snprintf(g_activities[0].name, sizeof(g_activities[0].name), "Run");
    snprintf(g_activities[1].id, sizeof(g_activities[1].id), "2");
    snprintf(g_activities[1].name, sizeof(g_activities[1].name), "Idle");
    snprintf(g_active_activity_id, sizeof(g_active_activity_id), "1");
    g_selected_activity = 1;

    /* Touch with Physical Nav off: no key focus is shown, so the running tile is the accent */
    g_touch_enabled = true;
    g_physical_nav_enabled = false;
    memset(g_backbuffer, 0, sizeof(g_backbuffer));
    render_activities_screen();
    uint16_t touch_px = g_backbuffer[(UI_CONTENT_Y + 40) * FB_WIDTH + 6 + M];
    CHECK(b8(touch_px) > r8(touch_px) + 40 && b8(touch_px) > 150,
          "running tile without key focus is not the accent colour (%04x, accent %04x)", touch_px, RGB_TEAL);

    /* Touch off shows key focus: green, so it differs from the teal focus on the other tile */
    g_touch_enabled = false;
    render_activities_screen();
    uint16_t nav_px = g_backbuffer[(UI_CONTENT_Y + 40) * FB_WIDTH + 6 + M];
    CHECK(g8(nav_px) > b8(nav_px) + 60 && g8(nav_px) > r8(nav_px) + 60,
          "running tile with key focus shown is not green (%04x)", nav_px);
    /* The idle tile's focus glows inside its own outline (lighter than without focus), not in a
       box outside it */
    uint16_t glow_px = g_backbuffer[(UI_CONTENT_Y + 40) * FB_WIDTH + 122 + M + 2]; /* just inside the outline */
    uint16_t gap_focus = g_backbuffer[(UI_CONTENT_Y + 40) * FB_WIDTH + 120];
    g_selected_activity = 0;
    render_activities_screen();
    uint16_t plain_px = g_backbuffer[(UI_CONTENT_Y + 40) * FB_WIDTH + 122 + M + 2];
    CHECK(g8(glow_px) + b8(glow_px) > g8(plain_px) + b8(plain_px) + 60,
          "the focused idle tile does not glow inside its outline (%04x, unfocused %04x)", glow_px, plain_px);
    CHECK(g_backbuffer[(UI_CONTENT_Y + 40) * FB_WIDTH + 120] == gap_focus, "the focus is drawn outside the tile");
    g_selected_activity = 1;
    /* Physical Nav with touch on shows key focus in the grid too: the same green running tile */
    g_touch_enabled = true;
    g_physical_nav_enabled = true;
    render_activities_screen();
    CHECK(g_backbuffer[(UI_CONTENT_Y + 40) * FB_WIDTH + 6 + M] == nav_px, "Physical Nav does not use the green running tile");
    g_physical_nav_enabled = false;
    g_touch_enabled = false;

    /* A theme that ships tile_active_overlay.png marks the running tile with it (here the plain
       art again, so no glow), unless Tile highlight is Glow: then it glows like any other, over a
       wallpaper too (the art is opaque where the glow is) */
    g_theme.grid_active_overlay = true;
    g_has_wallpaper = true;
    render_activities_screen();
    CHECK(g_backbuffer[(UI_CONTENT_Y + 40) * FB_WIDTH + 6 + M] != nav_px,
          "the theme's overlay image does not replace the glow under Tile highlight Theme");
    g_tile_highlight = TILE_HIGHLIGHT_GLOW;
    render_activities_screen();
    CHECK(g_backbuffer[(UI_CONTENT_Y + 40) * FB_WIDTH + 6 + M] == nav_px,
          "Tile highlight Glow does not glow over an overlay image and a wallpaper (%04x, want %04x)",
          g_backbuffer[(UI_CONTENT_Y + 40) * FB_WIDTH + 6 + M], nav_px);
    /* A focused top-row tile glows along its top edge too: nothing is clipped off */
    snprintf(g_active_activity_id, sizeof(g_active_activity_id), "-1");
    g_selected_activity = 0;
    render_activities_screen();
    uint16_t top_focus = g_backbuffer[(UI_CONTENT_Y + M) * FB_WIDTH + 6 + 56];
    g_selected_activity = 1;
    render_activities_screen();
    uint16_t top_plain = g_backbuffer[(UI_CONTENT_Y + M) * FB_WIDTH + 6 + 56];
    CHECK(g8(top_focus) + b8(top_focus) > g8(top_plain) + b8(top_plain) + 60,
          "a focused top-row tile does not glow at its top edge (%04x, unfocused %04x)", top_focus, top_plain);
    g_touch_enabled = true;
    g_has_wallpaper = false;

    unlink(tile);
    unlink(overlay);
    rmdir(grid);
    rmdir(dir);
    if (fail) return 1;
    printf("[+] test_remote_running_glow: any tile art glows from its outline: running green with key focus shown, accent otherwise; focus teal\n");
    return 0;
}
