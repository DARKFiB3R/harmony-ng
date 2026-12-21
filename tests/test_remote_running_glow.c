/*
 * test_remote_running_glow.c - The running activity on a textured grid tile is drawn from the
 * theme's tile art, not from tile_active_overlay.png: the art's bright frame lines are repainted
 * in the running colour and glow. That colour is green when key focus is shown (Physical Nav, or
 * touch off), so it can't be mistaken for the teal focus, and the theme accent otherwise.
 * Themes without neon art (Minecraft) get rounded rings that hug the tile instead, inside it, so a
 * top-row tile keeps its whole focus ring.
 * Writes a 112x86 tile with a bright 3 px frame and checks the line mask, the tint and both modes.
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

/* A greyscale tile: a bright frame 3 px wide around a dark interior, stored deflate */
static int write_tile(const char *path) {
    size_t raw_len = (size_t)(TW + 1) * TH;
    uint8_t raw[(TW + 1) * TH];
    memset(raw, 0, sizeof(raw));
    for (int y = 0; y < TH; y++)
        for (int x = 0; x < TW; x++)
            raw[y * (TW + 1) + 1 + x] = (x < 3 || y < 3 || x >= TW - 3 || y >= TH - 3) ? 0xE0 : 0x30; /* (0x20 would be recoloured as line art) */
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
    uint8_t ihdr[13] = {0, 0, 0, TW, 0, 0, 0, TH, 8, 0, 0, 0, 0};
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

    /* The sharp line mask: the frame and nothing inside it */
    const unsigned char *lines = fb_png_line_mask(tile, TW, TH);
    CHECK(lines, "no line mask for a readable tile");
    if (lines) {
        CHECK(lines[40 * TW + 1] == 255 && lines[1 * TW + 56] == 255, "the frame is not in the line mask");
        CHECK(lines[43 * TW + 56] == 0 && lines[10 * TW + 10] == 0, "the interior is in the line mask");
    }

    /* The tint repaints masked pixels in the colour at their brightness; the rest is untouched */
    const uint16_t grey = 0xE71C, green = 0x370A;
    fb_clip_reset();
    for (int j = 0; j < TH; j++)
        for (int i = 0; i < TW; i++) g_backbuffer[j * FB_WIDTH + i] = grey;
    fb_tint_mask(0, 0, TW, TH, lines, green);
    uint16_t edge = g_backbuffer[40 * FB_WIDTH + 1];
    CHECK(g8(edge) > 200 && r8(edge) < 80 && b8(edge) < 110, "a tinted frame pixel is not green (%04x)", edge);
    CHECK(g_backbuffer[43 * FB_WIDTH + 56] == grey, "the tint reached the tile's interior");

    /* Two activities on a textured grid; the first runs, the second has the selection */
    snprintf(g_theme.dir, sizeof(g_theme.dir), "%s", dir);
    g_theme.textured_grid = true;
    g_theme.grid_active_overlay = true;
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
    uint16_t touch_px = g_backbuffer[(UI_CONTENT_Y + 40) * FB_WIDTH + 7];
    CHECK(b8(touch_px) > r8(touch_px) + 40 && b8(touch_px) > 150,
          "running tile without key focus is not the accent colour (%04x, accent %04x)", touch_px, RGB_TEAL);

    /* Touch off shows key focus: green, so it differs from the teal focus on the other tile */
    g_touch_enabled = false;
    render_activities_screen();
    uint16_t nav_px = g_backbuffer[(UI_CONTENT_Y + 40) * FB_WIDTH + 7];
    CHECK(g8(nav_px) > b8(nav_px) + 60 && g8(nav_px) > r8(nav_px) + 60,
          "running tile with key focus shown is not green (%04x)", nav_px);
    /* The idle tile's focus glows inside its own frame (lighter than without focus), not in a box
       outside it */
    uint16_t glow_px = g_backbuffer[(UI_CONTENT_Y + 40) * FB_WIDTH + 122 + 5]; /* just inside the frame */
    uint16_t gap_focus = g_backbuffer[(UI_CONTENT_Y + 40) * FB_WIDTH + 120];
    g_selected_activity = 0;
    render_activities_screen();
    uint16_t plain_px = g_backbuffer[(UI_CONTENT_Y + 40) * FB_WIDTH + 122 + 5];
    CHECK(g8(glow_px) + b8(glow_px) > g8(plain_px) + b8(plain_px) + 60,
          "the focused idle tile's frame does not glow (%04x, unfocused %04x)", glow_px, plain_px);
    CHECK(g_backbuffer[(UI_CONTENT_Y + 40) * FB_WIDTH + 120] == gap_focus, "the focus is drawn outside the tile");
    g_selected_activity = 1;
    /* Physical Nav with touch on shows key focus in the grid too: the same green running tile */
    g_touch_enabled = true;
    g_physical_nav_enabled = true;
    render_activities_screen();
    CHECK(g_backbuffer[(UI_CONTENT_Y + 40) * FB_WIDTH + 7] == nav_px, "Physical Nav does not use the green running tile");
    g_physical_nav_enabled = false;
    g_touch_enabled = false;

    /* Themes without the overlay (Minecraft) keep outlines: the running tile in the theme's
       success colour, the focus in green. Drawn directly, as with a wallpaper. */
    g_theme.grid_active_overlay = false;
    g_has_wallpaper = true;
    render_activities_screen();
    uint16_t run_edge = g_backbuffer[(UI_CONTENT_Y + 40) * FB_WIDTH + 7];
    uint16_t focus_edge = g_backbuffer[(UI_CONTENT_Y + 40) * FB_WIDTH + 6 + TW + 4 + 1];
    CHECK(run_edge == RGB_GREEN, "running outline is not the theme's success colour (%04x, want %04x)", run_edge, RGB_GREEN);
    CHECK(focus_edge == 0x370A, "focus outline is not green (%04x)", focus_edge);
    /* A focused top-row tile keeps the top of its ring: the line on the content's second row */
    snprintf(g_active_activity_id, sizeof(g_active_activity_id), "-1");
    g_selected_activity = 0;
    render_activities_screen();
    int ring = 0;
    for (int x = 0; x < FB_WIDTH; x++) ring += g_backbuffer[(UI_CONTENT_Y + 1) * FB_WIDTH + x] == 0x370A;
    CHECK(ring > 40, "the top of a top-row tile's focus ring is clipped (%d green pixels)", ring);
    g_touch_enabled = true;
    g_has_wallpaper = false;

    unlink(tile);
    unlink(overlay);
    rmdir(grid);
    rmdir(dir);
    if (fail) return 1;
    printf("[+] test_remote_running_glow: running tiles glow green with key focus shown, accent otherwise\n");
    return 0;
}
