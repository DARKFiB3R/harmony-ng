/*
 * test_remote_theme_font.c - a theme font file whose data length field is near 4 GiB must be
 * refused before anything is allocated. On the remote (32-bit ARM) long is 32 bits: the old
 * length check converted the length to long, which made it negative, the check passed, the
 * allocation size wrapped to a few hundred bytes and memcpy() copied about 4 GiB into it.
 *
 * remote_theme.c is compiled into this test with long defined as int, so the host runs the
 * checks with the remote's widths; malloc() is replaced to record every request (requests above
 * 1 MiB fail, as the test only wants to see them).
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>

#include "remote/remote_theme.h"
#include "remote/remote_state.h"

static size_t s_biggest_request;
static void *test_malloc(size_t n) {
    if (n > s_biggest_request) s_biggest_request = n;
    return n > (1u << 20) ? NULL : malloc(n);
}

#define malloc test_malloc
#define long int
#include "../payload/source/remote/remote_theme.c"
#undef long
#undef malloc

static bool write_fixture(const char *path, const void *data, size_t size) {
    FILE *file = fopen(path, "wb");
    if (!file) return false;
    bool ok = fwrite(data, 1, size, file) == size;
    return fclose(file) == 0 && ok;
}

static bool test_screen_fonts(uint8_t *font, size_t size) {
    char root[] = "/tmp/hng_screen_fonts_XXXXXX";
    if (!mkdtemp(root)) return false;
    char data[128], themes[128], directory[128], normal[128], large[128], json[128];
    snprintf(data, sizeof(data), "%s/data", root);
    snprintf(themes, sizeof(themes), "%s/data/themes", root);
    snprintf(directory, sizeof(directory), "%s/data/themes/test", root);
    snprintf(normal, sizeof(normal), "%s/data/themes/test/standard.faa", root);
    snprintf(large, sizeof(large), "%s/data/themes/test/large.faa", root);
    snprintf(json, sizeof(json), "%s/data/themes/test/theme.json", root);
    const char settings[] = "{\"fonts\":{\"main\":\"standard.faa\",\"title\":\"standard.faa\"},"
        "\"fonts_large\":{\"main\":\"large.faa\",\"title\":\"large.faa\"},"
        "\"large_text\":[\"activity\",\"device\"]}";
    bool ok = false;
    if (mkdir(data, 0700) || mkdir(themes, 0700) || mkdir(directory, 0700)) goto cleanup;
    if (!write_fixture(normal, font, size)) goto cleanup;
    font[4] = 18;
    if (!write_fixture(large, font, size) || !write_fixture(json, settings, sizeof(settings) - 1)) goto cleanup;

    g_fs_root = root;
    theme_load("test");
    theme_apply_font_size(RF_FONT_XLARGE); /* Explicit theme sizes take precedence. */
    theme_select_fonts(VIEW_ACTIVITIES, false);
    if (g_theme.font_main->height != 12 || g_theme.font_title->height != 12) goto cleanup;
    theme_select_fonts(VIEW_DEVICES, false);
    if (g_theme.font_main->height != 18 || g_theme.font_title->height != 18) goto cleanup;
    theme_select_fonts(VIEW_DEVICE_BROWSER, false);
    if (g_theme.font_main->height != 12) goto cleanup;
    theme_select_fonts(VIEW_DEVICE_BROWSER, true);
    if (g_theme.font_main->height != 18) goto cleanup;
    theme_select_fonts(VIEW_SETTINGS, false);
    if (g_theme.font_main->height != 12) goto cleanup;

    theme_select_fonts(VIEW_DEVICES, false);
    theme_load("classic");
    theme_select_fonts(VIEW_DEVICES, false);
    if (g_theme.font_main != &g_font_main_classic || g_theme.font_title != &g_font_title_classic) goto cleanup;

    /* Reload with an unavailable large pair. Affected views keep their standard fonts. */
    unlink(large);
    theme_load("test");
    theme_select_fonts(VIEW_DEVICES, false);
    ok = g_theme.font_main->height == 12 && g_theme.font_title->height == 12;

cleanup:
    theme_load("classic");
    g_fs_root = "";
    unlink(json);
    unlink(large);
    unlink(normal);
    rmdir(directory);
    rmdir(themes);
    rmdir(data);
    rmdir(root);
    return ok;
}

int main(void) {
    char path[] = "/tmp/hng_font_XXXXXX";
    int fd = mkstemp(path);
    if (fd < 0) return 1;
    uint8_t file[4 + 2 + 4 + 95 * 7 + 16] = {0};
    memcpy(file, "FAA1", 4);
    file[4] = 12;
    file[5] = 10;
    uint32_t data_len = 0xFFFFFF00u; /* the file has 16 bytes of data */
    file[6] = data_len & 0xFF;
    file[7] = (data_len >> 8) & 0xFF;
    file[8] = (data_len >> 16) & 0xFF;
    file[9] = (data_len >> 24) & 0xFF;
    if (write(fd, file, sizeof(file)) != (ssize_t)sizeof(file)) return 1;
    close(fd);

    font_aa_t *font = load_font(path);
    unlink(path);
    if (font) {
        printf("[-] test_remote_theme_font: a font with a data length past the file end was loaded\n");
        return 1;
    }
    if (s_biggest_request > (1u << 20)) {
        printf("[-] test_remote_theme_font: the length check passed and %zu bytes were requested\n", s_biggest_request);
        return 1;
    }

    /* A good font still loads */
    fd = mkstemp(strcpy(path, "/tmp/hng_font_XXXXXX"));
    file[6] = 16; file[7] = 0; file[8] = 0; file[9] = 0;
    if (write(fd, file, sizeof(file)) != (ssize_t)sizeof(file)) return 1;
    close(fd);
    font = load_font(path);
    unlink(path);
    if (!font) {
        printf("[-] test_remote_theme_font: a well-formed font was refused\n");
        return 1;
    }
    free(font);
    printf("[+] test_remote_theme_font: a data length past the file end is refused with the remote's 32-bit long\n");
    if (!test_screen_fonts(file, sizeof(file))) {
        printf("[-] test_remote_theme_font: screen font selection or fallback failed\n");
        return 1;
    }
    printf("[+] test_remote_theme_font: per-screen fonts switch and fall back correctly\n");
    return 0;
}
