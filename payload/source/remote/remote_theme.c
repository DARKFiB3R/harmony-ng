#include "remote_theme.h"
#include "remote_state.h"
#include <dirent.h>

#define CUSTOM_ASSET_PREFIX "/data/assets/custom/"
#define STOCK_ASSET_PREFIX "/opt/luadraws/appscommon/asset/"

/* A macro, so g_theme's static initializer can use it too */
#define CLASSIC_PALETTE_INIT { \
    .bg = 0x0000, .card = 0x10A2, .card_sel = 0x1945, .card_border = 0x2965, .divider = 0x2965, \
    .outline = 0x2945, .text = 0xFFFF, .text_muted = 0xD6DA, .on_accent = 0x0000, .accent = 0x067A, \
    .success = 0x27E8, .danger = 0xFA08, .danger_dim = 0x8000, .warning = 0xFFE0, .warning_bg = 0x2100, \
    .info = 0x2D7F, .header = 0x0861, .status_bg = 0x0841, .icon_well = 0x18C3, .icon_well_sel = 0x2125, \
    .icon_well_border = 0x31A6, .icon_outline = 0x32A9, \
}
static const theme_palette_t CLASSIC_PALETTE = CLASSIC_PALETTE_INIT;

theme_t g_theme = {
    .name = "classic", .label = "Classic", .pal = CLASSIC_PALETTE_INIT,
    .font_main = &g_font_main_classic, .font_title = &g_font_title_classic,
    .font_main_base = &g_font_main_classic, .font_title_base = &g_font_title_classic,
    .line_art = { 245, 245, 250 },
};

enum { INSIDE_DEVICE = VIEW_COUNT, FONT_VIEW_COUNT };
static unsigned s_large_views;
static const font_aa_t *s_screen_main;
static const font_aa_t *s_screen_title;
/* The base fonts at the user's Font Size: what the views without large_text use */
static const font_aa_t *s_sized_main;
static const font_aa_t *s_sized_title;

static font_aa_t *s_scaled_main = NULL;
static font_aa_t *s_scaled_title = NULL;
/* The same for the menus, while they have a size of their own */
static const font_aa_t *s_menu_main, *s_menu_title;
static font_aa_t *s_menu_scaled_main, *s_menu_scaled_title;

/* Whole pixels that cover [from, from + len) of a glyph once scaled: the first one, and how many */
static int scaled_start(int from, int num, int den) {
    int v = from * num;
    return v >= 0 ? v / den : -((-v + den - 1) / den);
}

static int scaled_len(int from, int len, int num, int den) {
    return len ? -scaled_start(-(from + len), num, den) - scaled_start(from, num, den) : 0;
}

/* One scaled pixel along one axis: the two source pixels to blend and the weight of the second.
 * Returns the part of the pixel the glyph covers. */
static float scaled_pixel(int at, int from, int len, int num, int den, int *p0, int *p1, float *w) {
    float scale = (float)num / (float)den;
    float top = at > from * scale ? at : from * scale;
    float end = at + 1 < (from + len) * scale ? at + 1 : (from + len) * scale;
    float f = (at + 0.5f) / scale - 0.5f - from;
    if (f < 0) f = 0;
    *p0 = (int)f < len ? (int)f : len - 1;
    *p1 = *p0 + 1 < len ? *p0 + 1 : len - 1;
    *w = f - *p0;
    return end > top ? end - top : 0;
}

/* Every glyph is sampled on one grid, the scaled line: rounding each glyph's own top and height
 * put the letters of a word up to a pixel above or below each other. */
static font_aa_t *scale_font_aa(const font_aa_t *src, int num, int den) {
    if (!src || num <= 0 || num == den || den <= 0) return NULL;
    size_t total_px = 0;
    for (int i = 0; i < 95; i++) {
        const glyph_aa_t *sg = &src->glyphs[i];
        size_t px = (size_t)scaled_len(sg->ox, sg->w, num, den) * (size_t)scaled_len(sg->oy, sg->h, num, den);
        if (total_px + px > 65000u) continue;
        total_px += px;
    }
    font_aa_t *dst = malloc(sizeof(font_aa_t) + 95 * sizeof(glyph_aa_t) + (total_px ? total_px : 1));
    if (!dst) return NULL;
    glyph_aa_t *dg = (glyph_aa_t *)(dst + 1);
    uint8_t *alpha = (uint8_t *)(dg + 95);
    size_t off = 0;
    for (int i = 0; i < 95; i++) {
        const glyph_aa_t *sg = &src->glyphs[i];
        int dw = scaled_len(sg->ox, sg->w, num, den);
        int dh = scaled_len(sg->oy, sg->h, num, den);
        int left = scaled_start(sg->ox, num, den), top = scaled_start(sg->oy, num, den);
        dg[i].ox = (int8_t)left;
        dg[i].oy = (int8_t)top;
        dg[i].adv = (uint8_t)((sg->adv * num + den / 2) / den);
        if (!dw || !dh || off + (size_t)dw * (size_t)dh > total_px) {
            dg[i].w = 0;
            dg[i].h = 0;
            dg[i].offset = (uint16_t)off;
            continue;
        }
        dg[i].w = (uint8_t)dw;
        dg[i].h = (uint8_t)dh;
        dg[i].offset = (uint16_t)off;
        const uint8_t *sa = src->alpha_data + sg->offset;
        uint8_t *da = alpha + off;
        for (int y = 0; y < dh; y++) {
            int y0, y1;
            float wy, cy = scaled_pixel(top + y, sg->oy, sg->h, num, den, &y0, &y1, &wy);
            for (int x = 0; x < dw; x++) {
                int x0, x1;
                float wx, cx = scaled_pixel(left + x, sg->ox, sg->w, num, den, &x0, &x1, &wx);
                float a00 = sa[y0 * sg->w + x0];
                float a10 = sa[y0 * sg->w + x1];
                float a01 = sa[y1 * sg->w + x0];
                float a11 = sa[y1 * sg->w + x1];
                float val = a00 * (1 - wx) * (1 - wy) + a10 * wx * (1 - wy) +
                            a01 * (1 - wx) * wy + a11 * wx * wy;
                int iv = (int)(val * cx * cy + 0.5f);
                da[y * dw + x] = (uint8_t)(iv < 0 ? 0 : (iv > 255 ? 255 : iv));
            }
        }
        off += (size_t)dw * (size_t)dh;
    }
    dst->height = (uint8_t)((src->height * num + den - 1) / den);
    dst->ascent = (uint8_t)((src->ascent * num + den - 1) / den);
    dst->glyphs = dg;
    dst->alpha_data = alpha;
    return dst;
}

/* The original keypad uses large digits, independent of list font preferences.
   Cached once; it owns its storage and never borrows a replaceable theme font. */
const font_aa_t *theme_keypad_font(void) {
    static font_aa_t *digits;
    if(!digits)digits=scale_font_aa(&g_font_main_classic,2,1);
    return digits ? digits : &g_font_title_classic;
}

/* One scaled face shared by all tiles. Invalidate it when the theme changes. */
static font_aa_t *tile_scaled;
static const font_aa_t *tile_base;
static int tile_extra;
const font_aa_t *theme_tile_face(const font_aa_t *base, int extra) {
    if (!extra || !base || !base->height) return base;
    if (tile_base != base || tile_extra != extra) {
        free(tile_scaled);
        tile_scaled = scale_font_aa(base, base->height + extra, base->height);
        tile_base = base;
        tile_extra = extra;
    }
    return tile_scaled ? tile_scaled : base;
}

int theme_grid_index(int cols, int rows) {
    if (cols < 1 || cols > THEME_GRID_COLS || rows < 1 || rows > THEME_GRID_ROWS) return -1;
    return (cols - 1) * THEME_GRID_ROWS + rows - 1;
}

const theme_tile_t *theme_grid_tile(int cols, int rows) {
    int i = theme_grid_index(cols, rows);
    return i >= 0 && g_theme.grid_tiles[i].set ? &g_theme.grid_tiles[i] : NULL;
}

/* Font names in "grid_tiles", the roles of "fonts" */
static const struct { const char *name; size_t offset; } TILE_FONTS[] = {
    { "main", offsetof(theme_t, font_main_base) },
    { "title", offsetof(theme_t, font_title_base) },
    { "main_large", offsetof(theme_t, font_main_large) },
    { "main_xlarge", offsetof(theme_t, font_main_xlarge) },
    { "title_large", offsetof(theme_t, font_title_large) },
    { "title_xlarge", offsetof(theme_t, font_title_xlarge) },
    { "display", offsetof(theme_t, font_display) },
};

const font_aa_t *theme_grid_tile_font(const theme_tile_t *tile) {
    const font_aa_t *face = *(const font_aa_t *const *)((const char *)&g_theme + TILE_FONTS[tile->font].offset);
    if (!face) face = g_theme.font_main_base;
    if (!face || !g_font_size) return face;
    /* A face of the theme near the wanted size is sharper than a scaled one */
    const font_aa_t *const mains[] = { g_theme.font_main_large, g_theme.font_main_xlarge, g_theme.font_main_xxlarge };
    const font_aa_t *const titles[] = { g_theme.font_title_large, g_theme.font_title_xlarge };
    bool title = !strncmp(TILE_FONTS[tile->font].name, "title", 5);
    const font_aa_t *const *own = title ? titles : mains, *best = NULL;
    int want = face->height + 2 * g_font_size, off = 3;
    for (int i = 0; i < (title ? 2 : 3) && strcmp(TILE_FONTS[tile->font].name, "display"); i++) {
        if (!own[i] || own[i]->height <= face->height || abs(own[i]->height - want) >= off) continue;
        best = own[i];
        off = abs(best->height - want);
    }
    return best ? best : theme_tile_face(face, 2 * g_font_size);
}

bool theme_tile_art(int cols, int rows, bool active, char *out, size_t len) {
    const char *suffix = active ? "_active_overlay" : "";
    int i = theme_grid_index(cols, rows), n;
    if (i >= 0 && ((active ? g_theme.grid_art_active : g_theme.grid_art) & (1u << i)))
        n = snprintf(out, len, "%s/grid/tile_%dx%d%s.png", g_theme.dir, cols, rows, suffix);
    else if (active && !g_theme.grid_active_overlay) return false;
    else n = snprintf(out, len, "%s/grid/tile%s.png", g_theme.dir, suffix);
    return n > 0 && (size_t)n < len;
}

/* The theme's faces for a text size, or its base faces scaled */
static void sized_fonts(int size, const font_aa_t **main_f, const font_aa_t **title_f, font_aa_t **scaled_main, font_aa_t **scaled_title) {
    free(*scaled_main); *scaled_main = NULL;
    free(*scaled_title); *scaled_title = NULL;
    *main_f = g_theme.font_main_base;
    *title_f = g_theme.font_title_base;
    if (size < RF_FONT_LARGE || size > MENU_FONT_XXLARGE) return;
    const bool large = size == RF_FONT_LARGE, xxl = size == MENU_FONT_XXLARGE;
    const int mul = large ? 5 : 7, div = large ? 4 : 5;
    /* At XXL the titles, which are larger already, stay as they are at XL */
    const font_aa_t *main_own = large ? g_theme.font_main_large : xxl ? g_theme.font_main_xxlarge : g_theme.font_main_xlarge;
    const font_aa_t *title_own = large ? g_theme.font_title_large : g_theme.font_title_xlarge;
    if (!main_own) main_own = *scaled_main = scale_font_aa(g_theme.font_main_base, xxl ? 5 : mul, xxl ? 3 : div);
    if (!title_own) title_own = *scaled_title = scale_font_aa(g_theme.font_title_base, mul, div);
    if (main_own) *main_f = main_own;
    if (title_own) *title_f = title_own;
}

void theme_apply_font_size(int font_size) {
    free(tile_scaled);
    tile_scaled = NULL;
    tile_base = NULL;
    if (!g_theme.font_main_base) g_theme.font_main_base = &g_font_main_classic;
    if (!g_theme.font_title_base) g_theme.font_title_base = &g_font_title_classic;
    /* A theme's large_text views keep its own fonts (theme_select_fonts); every other view
       follows the user's Font Size */
    sized_fonts(font_size, &s_sized_main, &s_sized_title, &s_scaled_main, &s_scaled_title);
    sized_fonts(g_menu_font_size, &s_menu_main, &s_menu_title, &s_menu_scaled_main, &s_menu_scaled_title);
    g_theme.font_main = s_sized_main;
    g_theme.font_title = s_sized_title;
}

const font_aa_t *theme_menu_font(void) {
    return g_menu_font_size >= 0 && s_menu_main ? s_menu_main : s_sized_main ? s_sized_main : g_theme.font_main;
}

void theme_select_menu_fonts(void) {
    if (g_menu_font_size < 0 || !s_menu_main) return;
    g_theme.font_main = s_menu_main;
    g_theme.font_title = s_menu_title;
}

/* The name is a step above the value, and both follow the text size */
const font_aa_t *theme_card_name_font(void) {
    return menu_font_size() == RF_FONT_NORMAL && g_theme.font_main_large ? g_theme.font_main_large : theme_menu_font();
}

const font_aa_t *theme_card_value_font(void) {
    if (menu_font_size() != RF_FONT_NORMAL && g_theme.font_main_large) return g_theme.font_main_large;
    return g_theme.font_main_base ? g_theme.font_main_base : &g_font_main;
}

void theme_select_card_fonts(void) {
    g_theme.font_main = theme_card_name_font();
    g_theme.font_title = g_menu_font_size >= 0 && s_menu_title ? s_menu_title : s_sized_title ? s_sized_title : g_theme.font_title_base;
}

static const struct { const char *name; size_t offset; } PALETTE_ROLES[] = {
#define ROLE(r) { #r, offsetof(theme_palette_t, r) }
    ROLE(bg), ROLE(card), ROLE(card_sel), ROLE(card_border), ROLE(divider), ROLE(outline), ROLE(text),
    ROLE(text_muted), ROLE(on_accent), ROLE(accent), ROLE(success), ROLE(danger), ROLE(danger_dim),
    ROLE(warning), ROLE(warning_bg), ROLE(info), ROLE(header), ROLE(status_bg), ROLE(icon_well),
    ROLE(icon_well_sel), ROLE(icon_well_border), ROLE(icon_outline),
#undef ROLE
};

static bool readable(const char *path) {
    char buf[256];
    return access(remote_fs_path(path, buf, sizeof(buf)), R_OK) == 0;
}

static char *read_file(const char *path, long *size_out) {
    char buf[256];
    FILE *f = fopen(remote_fs_path(path, buf, sizeof(buf)), "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *data = (size > 0 && size < 512 * 1024) ? malloc(size + 1) : NULL;
    if (data && fread(data, 1, size, f) != (size_t)size) {
        free(data);
        data = NULL;
    }
    fclose(f);
    if (data) data[size] = '\0';
    if (size_out) *size_out = size;
    return data;
}

/* A font in the .faa format the host renderer writes (tools/remote_render, "font"):
   "FAA1", height, ascent, data length (u32 LE), 95 glyphs of w, h, ox, oy, adv, offset (u16 LE)
   for ASCII 32..126, then the alpha data. One allocation, so free() releases it. */
static font_aa_t *load_font(const char *path) {
    long size = 0;
    uint8_t *file = (uint8_t *)read_file(path, &size);
    const long head = 4 + 2 + 4, glyphs = 95 * 7;
    if (!file || size < head + glyphs || memcmp(file, "FAA1", 4) != 0) {
        free(file);
        return NULL;
    }
    uint32_t data_len = file[6] | file[7] << 8 | (uint32_t)file[8] << 16 | (uint32_t)file[9] << 24;
    /* Unsigned and without a sum: on the remote long is 32 bits, so (long)data_len went negative
     * for a length of 2 GiB or more, the check passed, and the allocation below wrapped */
    if (data_len > (unsigned long)(size - head - glyphs)) {
        free(file);
        return NULL;
    }
    font_aa_t *font = malloc(sizeof(font_aa_t) + 95 * sizeof(glyph_aa_t) + data_len);
    if (!font) {
        free(file);
        return NULL;
    }
    glyph_aa_t *g = (glyph_aa_t *)(font + 1);
    uint8_t *alpha = (uint8_t *)(g + 95);
    for (int i = 0; i < 95; i++) {
        const uint8_t *r = file + head + i * 7;
        g[i] = (glyph_aa_t){ r[0], r[1], (int8_t)r[2], (int8_t)r[3], r[4], (uint16_t)(r[5] | r[6] << 8) };
        if (g[i].offset + g[i].w * g[i].h > data_len) g[i].w = g[i].h = 0;
    }
    memcpy(alpha, file + head + glyphs, data_len);
    font->height = file[4];
    font->ascent = file[5];
    font->glyphs = g;
    font->alpha_data = alpha;
    free(file);
    return font;
}

static void set_font(const font_aa_t **slot, const font_aa_t *classic, const cJSON *fonts, const char *role) {
    if (*slot != classic) free((void *)*slot);
    *slot = classic;
    const cJSON *file = cJSON_GetObjectItem(fonts, role);
    if (!cJSON_IsString(file)) return;
    char path[160];
    snprintf(path, sizeof(path), "%s/%s", g_theme.dir, file->valuestring);
    font_aa_t *font = load_font(path);
    if (font) *slot = font;
    else printf("[-] Theme %s: can't load font %s\n", g_theme.name, path);
}

static unsigned read_large_views(const cJSON *root) {
    static const char *const views[FONT_VIEW_COUNT] = {
        [VIEW_ACTIVITIES] = "activities", [VIEW_DEVICES] = "activity",
        [VIEW_DEVICE_BROWSER] = "devices", [VIEW_SETTINGS] = "settings",
        [INSIDE_DEVICE] = "device",
    };
    unsigned mask = 0;
    const cJSON *view;
    cJSON_ArrayForEach(view, cJSON_GetObjectItem(root, "large_text")) {
        if (!cJSON_IsString(view)) continue;
        for (unsigned i = 0; i < FONT_VIEW_COUNT; i++) {
            if (views[i] && strcmp(views[i], view->valuestring) == 0) mask |= 1u << i;
        }
    }
    return mask;
}

/* The pages of cards outside Settings. The activities keep the size of their own, and so does a
 * grid of an activity's buttons. */
static bool card_page(unsigned view) {
    return g_theme.menus == MENUS_CARDS && home_page_index(view) < 0 && view != VIEW_SETTINGS && view != VIEW_PAIRING &&
           view != VIEW_NOT_PAIRED && view != VIEW_APP && !(view == VIEW_DEVICES && activity_grid() != RF_GRID_DEFAULT);
}

void theme_select_fonts(unsigned view, bool inside_device) {
    if (card_page(view)) {
        theme_select_card_fonts();
        return;
    }
    if (g_theme.menus != MENUS_CARDS && !s_large_views && g_menu_font_size < 0) return;
    if (g_menu_font_size >= 0 && (view == VIEW_SETTINGS || view == VIEW_PAIRING || view == VIEW_NOT_PAIRED)) {
        theme_select_menu_fonts();
        return;
    }
    if (view == VIEW_DEVICE_BROWSER && inside_device) view = INSIDE_DEVICE;
    if (home_page_index(view) > 0) view = VIEW_ACTIVITIES; /* pages of one list */
    bool large = view < FONT_VIEW_COUNT && (s_large_views & (1u << view));
    const font_aa_t *sized_main = s_sized_main ? s_sized_main : g_theme.font_main_base;
    const font_aa_t *sized_title = s_sized_title ? s_sized_title : g_theme.font_title_base;
    /* With a grid of the user's own, a larger Font Size takes precedence over the theme's fixed faces. */
    if (view == VIEW_ACTIVITIES && g_font_size != RF_FONT_NORMAL && (g_home_grid || g_tile_style)) large = false;
    if (large) {   /* the theme's own large fonts, or its base fonts when it names none */
        g_theme.font_main = s_screen_main ? s_screen_main : g_theme.font_main_base;
        g_theme.font_title = s_screen_title ? s_screen_title : g_theme.font_title_base;
    } else {       /* the user's Font Size */
        g_theme.font_main = sized_main;
        g_theme.font_title = sized_title;
    }
}

/* "#RRGGBB" as RGB565 */
static bool parse_colour(const char *s, uint16_t *out) {
    unsigned int r, g, b;
    if (!s || strlen(s) != 7 || sscanf(s, "#%2x%2x%2x", &r, &g, &b) != 3) return false;
    *out = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
    return true;
}

static void read_palette(const cJSON *root, theme_palette_t *pal) {
    const cJSON *palette = cJSON_GetObjectItem(root, "palette");
    for (size_t i = 0; i < sizeof(PALETTE_ROLES) / sizeof(PALETTE_ROLES[0]); i++) {
        const cJSON *c = cJSON_GetObjectItem(palette, PALETTE_ROLES[i].name);
        if (cJSON_IsString(c)) parse_colour(c->valuestring, (uint16_t *)((char *)pal + PALETTE_ROLES[i].offset));
    }
}

/* The active theme and the picker must use the same label. Leave complete
 * UTF-8 characters at the end of a long custom name. */
static void theme_label(const cJSON *root, const char *name, char *out, size_t size) {
    const cJSON *label = cJSON_GetObjectItem(root, "name");
    const char *text = cJSON_IsString(label) && label->valuestring[0] ? label->valuestring : name;
    size_t n = strlen(text);
    if (n >= size) {
        n = size - 1;
        while (n && (text[n] & 0xc0) == 0x80) n--;
    }
    memcpy(out, text, n);
    out[n] = 0;
}

static int preview_order(const void *a, const void *b) {
    const theme_preview_t *left = a, *right = b;
    /* Pair Dark with Light. Keep Classic after the six bundled themes,
     * followed by user-installed themes in name order. */
    int l = rf_theme_id(left->name), r = rf_theme_id(right->name);
    if (l <= 1) l = l ? 256 : 257;
    if (r <= 1) r = r ? 256 : 257;
    return l == r ? strcmp(left->name, right->name) : l - r;
}

int theme_list_previews(theme_preview_t **out) {
    char buf[256];
    int count = 1, capacity = 8;
    theme_preview_t *items = malloc(capacity * sizeof(*items));
    *out = NULL;
    if (!items) return 0;
    items[0] = (theme_preview_t){ "classic", "Classic", CLASSIC_PALETTE };
    DIR *dir = opendir(remote_fs_path(THEME_DIR, buf, sizeof(buf)));
    struct dirent *e;
    while (dir && (e = readdir(dir)) != NULL) {
        char name[sizeof(items->name)];
        size_t len = strlen(e->d_name);
        if (e->d_name[0] == '.' || len >= sizeof(name) || !strcmp(e->d_name, "classic")) continue;
        memcpy(name, e->d_name, len + 1);
        char path[160];
        snprintf(path, sizeof(path), THEME_DIR "/%s/theme.json", name);
        char *json = read_file(path, NULL);
        cJSON *root = json ? cJSON_Parse(json) : NULL;
        free(json);
        if (!cJSON_IsObject(root)) { cJSON_Delete(root); continue; }
        if (count == capacity) {
            theme_preview_t *more = realloc(items, 2 * capacity * sizeof(*items));
            if (!more) { cJSON_Delete(root); break; }
            items = more;
            capacity *= 2;
        }
        theme_preview_t *item = &items[count++];
        memcpy(item->name, name, len + 1);
        theme_label(root, name, item->label, sizeof(item->label));
        item->pal = CLASSIC_PALETTE;
        read_palette(root, &item->pal);
        cJSON_Delete(root);
    }
    if (dir) closedir(dir);
    qsort(items, count, sizeof(*items), preview_order);
    *out = items;
    return count;
}

/* A whole number from 0 to max, or fallback */
static uint8_t tile_number(const cJSON *tile, const char *key, int max, int fallback) {
    const cJSON *v = cJSON_GetObjectItem(tile, key);
    return (uint8_t)(cJSON_IsNumber(v) && v->valuedouble >= 0 && v->valuedouble <= max ? v->valueint : fallback);
}

/* Per grid size: tile art found in the package, and the placement from "grid_tiles" */
static void read_grid_sizes(const cJSON *root) {
    g_theme.grid_art = g_theme.grid_art_active = 0;
    memset(g_theme.grid_tiles, 0, sizeof(g_theme.grid_tiles));
    if (!g_theme.textured_grid) return;
    const cJSON *tiles = cJSON_GetObjectItem(root, "grid_tiles");
    for (int cols = 1; cols <= THEME_GRID_COLS; cols++) {
        for (int rows = 1; rows <= THEME_GRID_ROWS; rows++) {
            int i = theme_grid_index(cols, rows);
            char path[112], key[16];
            snprintf(key, sizeof(key), "%dx%d", cols, rows);
            snprintf(path, sizeof(path), "%s/grid/tile_%s.png", g_theme.dir, key);
            if (readable(path)) g_theme.grid_art |= 1u << i;
            snprintf(path, sizeof(path), "%s/grid/tile_%s_active_overlay.png", g_theme.dir, key);
            if (readable(path)) g_theme.grid_art_active |= 1u << i;
            const cJSON *tile = cJSON_GetObjectItem(tiles, key);
            if (!cJSON_IsObject(tile)) continue;
            theme_tile_t *t = &g_theme.grid_tiles[i];
            t->icon = tile_number(tile, "icon", 128, 0);
            t->gap = tile_number(tile, "gap", 40, 3);
            t->pad = tile_number(tile, "pad", 40, 14);
            t->label = !cJSON_IsFalse(cJSON_GetObjectItem(tile, "label"));
            t->set = t->icon >= 8;
            const cJSON *font = cJSON_GetObjectItem(tile, "font");
            for (size_t f = 0; cJSON_IsString(font) && f < sizeof(TILE_FONTS) / sizeof(TILE_FONTS[0]); f++)
                if (!strcmp(font->valuestring, TILE_FONTS[f].name)) t->font = (uint8_t)f;
        }
    }
}

void theme_load(const char *name) {
    const font_aa_t *main_font = g_theme.font_main_base ? g_theme.font_main_base : &g_font_main_classic;
    const font_aa_t *title_font = g_theme.font_title_base ? g_theme.font_title_base : &g_font_title_classic;
    snprintf(g_theme.name, sizeof(g_theme.name), "classic");
    snprintf(g_theme.label, sizeof(g_theme.label), "Classic");
    g_theme.dir[0] = '\0';
    g_theme.pal = CLASSIC_PALETTE;
    g_theme.layout = THEME_LAYOUT_LIST;
    g_theme.wallpaper[0] = '\0';
    g_theme.line_art[0] = 245; g_theme.line_art[1] = 245; g_theme.line_art[2] = 250;
    g_theme.font_main_base = main_font;
    g_theme.font_title_base = title_font;
    g_theme.font_main = main_font;
    g_theme.font_title = title_font;

    cJSON *root = NULL;
    if (name && name[0] && strcmp(name, "classic") != 0 && !strchr(name, '/')) {
        char path[160];
        snprintf(path, sizeof(path), THEME_DIR "/%s/theme.json", name);
        char *json = read_file(path, NULL);
        root = json ? cJSON_Parse(json) : NULL;
        free(json);
        if (root) {
            snprintf(g_theme.name, sizeof(g_theme.name), "%s", name);
            /* A palette variant only overrides colour roles (and optionally its own
               wallpaper.png). Resolve shared fonts, icons and stock glyphs from its sibling. */
            const cJSON *assets = cJSON_GetObjectItem(root, "assets");
            const char *dir = cJSON_IsString(assets) ? assets->valuestring : "";
            if (!*dir || strlen(dir) >= sizeof(g_theme.name) ||
                dir[strspn(dir, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")])
                dir = name;
            snprintf(g_theme.dir, sizeof(g_theme.dir), THEME_DIR "/%s", dir);
            theme_label(root, name, g_theme.label, sizeof(g_theme.label));
        } else {
            printf("[-] Theme %s: can't read %s, using Classic\n", name, path);
        }
    }

    read_palette(root, &g_theme.pal);
    const cJSON *line_art = cJSON_GetObjectItem(root, "line_art");
    unsigned int lr, lg, lb;
    if (cJSON_IsString(line_art) && strlen(line_art->valuestring) == 7 &&
        sscanf(line_art->valuestring, "#%2x%2x%2x", &lr, &lg, &lb) == 3) {
        g_theme.line_art[0] = (uint8_t)lr; g_theme.line_art[1] = (uint8_t)lg; g_theme.line_art[2] = (uint8_t)lb;
    }
    const cJSON *fonts = cJSON_GetObjectItem(root, "fonts");
    set_font(&g_theme.font_main_base, &g_font_main_classic, fonts, "main");
    set_font(&g_theme.font_title_base, &g_font_title_classic, fonts, "title");
    set_font(&g_theme.font_main_large, NULL, fonts, "main_large");
    set_font(&g_theme.font_main_xlarge, NULL, fonts, "main_xlarge");
    set_font(&g_theme.font_main_xxlarge, NULL, fonts, "main_xxlarge");
    set_font(&g_theme.font_title_large, NULL, fonts, "title_large");
    set_font(&g_theme.font_title_xlarge, NULL, fonts, "title_xlarge");
    set_font(&g_theme.font_display, NULL, fonts, "display");
    set_font(&g_theme.key_digits, NULL, fonts, "key_digits");
    set_font(&g_theme.key_letters, NULL, fonts, "key_letters");
    set_font(&g_theme.font_progress, NULL, fonts, "progress");
    g_theme.font_main = g_theme.font_main_base;
    g_theme.font_title = g_theme.font_title_base;
    g_theme.icon_light = cJSON_IsTrue(cJSON_GetObjectItem(root, "icon_light"));
    s_large_views = read_large_views(root);
    const cJSON *screen_fonts = s_large_views ? cJSON_GetObjectItem(root, "fonts_large") : NULL;
    set_font(&s_screen_main, NULL, screen_fonts, "main");
    set_font(&s_screen_title, NULL, screen_fonts, "title");
    const cJSON *rows = cJSON_GetObjectItemCaseSensitive(root, "rows");
    g_theme.glass_rows = cJSON_IsString(rows) && !strcmp(rows->valuestring, "glass");
    g_theme.flat_rows = cJSON_IsString(rows) && !strcmp(rows->valuestring, "flat");
    const cJSON *pad = cJSON_GetObjectItemCaseSensitive(root, "keypad");
    g_theme.telephone_keypad = cJSON_IsString(pad) && !strcmp(pad->valuestring, "telephone");
    const cJSON *nav = cJSON_GetObjectItemCaseSensitive(root, "navigation");
    g_theme.footer_navigation = cJSON_IsString(nav) && !strcmp(nav->valuestring, "footer");
    const cJSON *header = cJSON_GetObjectItemCaseSensitive(root, "header");
    g_theme.title_left = cJSON_IsString(header) && !strcmp(header->valuestring, "title_left");
    const cJSON *menus = cJSON_GetObjectItemCaseSensitive(root, "menus");
    const cJSON *buttons = cJSON_GetObjectItem(root, "activity_grid");
    static const struct { const char *name; uint8_t grid; } GRIDS[] = {
        { "1x2", RF_GRID_1X2 }, { "1x3", RF_GRID_1X3 }, { "2x3", RF_GRID_2X3 },
        { "2x4", RF_GRID_2X4 }, { "2x5", RF_GRID_2X5 }, { "3x5", RF_GRID_3X5 }
    };
    g_theme.activity_grid = RF_GRID_DEFAULT;
    for (size_t i = 0; cJSON_IsString(buttons) && i < sizeof(GRIDS) / sizeof(GRIDS[0]); i++)
        if (!strcmp(buttons->valuestring, GRIDS[i].name)) g_theme.activity_grid = GRIDS[i].grid;
    g_theme.menus = !cJSON_IsString(menus) ? MENUS_DEFAULT : !strcmp(menus->valuestring, "cards") ? MENUS_CARDS :
                    !strcmp(menus->valuestring, "rows") ? MENUS_ROWS : MENUS_DEFAULT;
    g_theme.spacious_list = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "spacious_list"));
    g_theme.list_uppercase = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "list_uppercase"));
    g_theme.wrap_first = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "wrap_first"));
    const cJSON *pitch = cJSON_GetObjectItemCaseSensitive(root, "list_pitch");
    const cJSON *height = cJSON_GetObjectItemCaseSensitive(root, "footer_height");
    g_theme.list_pitch = cJSON_IsNumber(pitch) && pitch->valueint >= 72 && pitch->valueint <= 80
        && pitch->valuedouble == pitch->valueint ? pitch->valueint : 72;
    g_theme.footer_height = cJSON_IsNumber(height) && height->valueint >= 28 && height->valueint <= 44
        && height->valuedouble == height->valueint ? height->valueint : 28;
    const cJSON *center = cJSON_GetObjectItemCaseSensitive(root, "footer_center");
    g_theme.footer_help = g_theme.footer_navigation && cJSON_IsString(center) &&
                          !strcmp(center->valuestring, "help");
    const cJSON *footer_opacity = cJSON_GetObjectItemCaseSensitive(root, "footer_opacity");
    g_theme.footer_opacity = 100;
    if (cJSON_IsNumber(footer_opacity) && footer_opacity->valuedouble >= 0 && footer_opacity->valuedouble <= 100)
        g_theme.footer_opacity = (uint8_t)footer_opacity->valuedouble;
    const cJSON *layout = cJSON_GetObjectItem(root, "layout");
    if (cJSON_IsString(layout) && strcmp(layout->valuestring, "grid") == 0) g_theme.layout = THEME_LAYOUT_GRID;
    if (cJSON_IsString(layout) && strcmp(layout->valuestring, "carousel") == 0) g_theme.layout = THEME_LAYOUT_CAROUSEL;
    const cJSON *grid_style = cJSON_GetObjectItem(root, "grid_style");
    g_theme.textured_grid = cJSON_IsString(grid_style) && strcmp(grid_style->valuestring, "textured") == 0;
    g_theme.grid_active_overlay = false;
    g_theme.grid_icon_offset_y = 0;
    if (g_theme.textured_grid) {
        char path[96];
        snprintf(path, sizeof(path), "%s/grid/tile_active_overlay.png", g_theme.dir);
        g_theme.grid_active_overlay = readable(path);
    }
    read_grid_sizes(root);
    g_theme.grid_art_outline = g_theme.textured_grid && cJSON_IsTrue(cJSON_GetObjectItem(root, "grid_art_outline"));
    const cJSON *icon_offset = cJSON_GetObjectItem(root, "grid_icon_offset_y");
    if (g_theme.textured_grid && cJSON_IsNumber(icon_offset) &&
        icon_offset->valuedouble == icon_offset->valueint &&
        icon_offset->valueint >= 0 && icon_offset->valueint <= 12) {
        g_theme.grid_icon_offset_y = icon_offset->valueint;
    }
    g_theme.grid_uppercase = g_theme.textured_grid && cJSON_IsTrue(cJSON_GetObjectItem(root, "grid_uppercase"));
    memset(g_theme.grid_labels, 0, sizeof(g_theme.grid_labels));
    const cJSON *labels = cJSON_GetObjectItem(root, "grid_labels");
    if (g_theme.textured_grid && cJSON_IsObject(labels)) {
        size_t i = 0;
        const cJSON *label;
        cJSON_ArrayForEach(label, labels) {
            if (i == sizeof(g_theme.grid_labels) / sizeof(g_theme.grid_labels[0])) break;
            if (!cJSON_IsString(label) || !label->string || !label->string[0] || !label->valuestring[0] ||
                strlen(label->string) >= sizeof(g_theme.grid_labels[0].id) ||
                strlen(label->valuestring) >= sizeof(g_theme.grid_labels[0].label)) continue;
            strcpy(g_theme.grid_labels[i].id, label->string);
            strcpy(g_theme.grid_labels[i++].label, label->valuestring);
        }
    }
    memset(g_theme.grid_wide_icons, 0, sizeof(g_theme.grid_wide_icons));
    const cJSON *wide_icons = cJSON_GetObjectItem(root, "grid_wide_icons");
    if (g_theme.textured_grid && cJSON_IsArray(wide_icons)) {
        size_t i = 0;
        const cJSON *id;
        cJSON_ArrayForEach(id, wide_icons) {
            if (i == sizeof(g_theme.grid_wide_icons) / sizeof(g_theme.grid_wide_icons[0])) break;
            if (!cJSON_IsString(id) || !id->valuestring[0] ||
                strlen(id->valuestring) >= sizeof(g_theme.grid_wide_icons[0])) continue;
            snprintf(g_theme.grid_wide_icons[i++], sizeof(g_theme.grid_wide_icons[0]), "%s", id->valuestring);
        }
    }
    const cJSON *wallpaper = cJSON_GetObjectItem(root, "wallpaper");
    if (cJSON_IsString(wallpaper) && strcmp(wallpaper->valuestring, "none") == 0) {
        snprintf(g_theme.wallpaper, sizeof(g_theme.wallpaper), "none");
    } else if (cJSON_IsString(wallpaper) && wallpaper->valuestring[0]) {
        char own[sizeof(g_theme.wallpaper)];
        int n = snprintf(own, sizeof(own), THEME_DIR "/%s/%s", g_theme.name, wallpaper->valuestring);
        if (n > 0 && (size_t)n < sizeof(own) && readable(own))
            memcpy(g_theme.wallpaper, own, (size_t)n + 1);
        else
            snprintf(g_theme.wallpaper, sizeof(g_theme.wallpaper), "%s/%s", g_theme.dir, wallpaper->valuestring);
    }
    g_theme.glass_controls = !strcmp(g_theme.wallpaper, "none") &&
                             cJSON_IsTrue(cJSON_GetObjectItem(root, "glass_controls"));
    cJSON_Delete(root);
    theme_apply_font_size(g_font_size);
}

bool theme_available(const char *name) {
    if (!name || !name[0] || strchr(name, '/') || strlen(name) >= 32) return false;
    if (!strcmp(name, "classic")) return true;
    char path[160];
    snprintf(path, sizeof(path), THEME_DIR "/%s/theme.json", name);
    char *json = read_file(path, NULL);
    cJSON *root = json ? cJSON_Parse(json) : NULL;
    bool valid = cJSON_IsObject(root);
    cJSON_Delete(root);
    free(json);
    return valid;
}

void theme_next_name(char *out, size_t len) {
    theme_next_after(g_theme.name, out, len);
}

void theme_next_after(const char *current, char *out, size_t len) {
    /* The next name after the current one in sort order; Classic sorts before every theme */
    char next[32] = "", buf[256];
    bool is_classic = strcmp(current, "classic") == 0;
    DIR *d = opendir(remote_fs_path(THEME_DIR, buf, sizeof(buf)));
    struct dirent *e;
    while (d && (e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.' || strlen(e->d_name) >= sizeof(next) || strcmp(e->d_name, "classic") == 0) continue;
        char json[160];
        snprintf(json, sizeof(json), THEME_DIR "/%s/theme.json", e->d_name);
        if (!readable(json)) continue;
        if ((is_classic || strcmp(e->d_name, current) > 0) && (!next[0] || strcmp(e->d_name, next) < 0)) {
            snprintf(next, sizeof(next), "%s", e->d_name);
        }
    }
    if (d) closedir(d);
    snprintf(out, len, "%s", next[0] ? next : "classic");
}

const char *theme_grid_label(const char *activity_id, const char *fallback) {
    for (size_t i = 0; i < sizeof(g_theme.grid_labels) / sizeof(g_theme.grid_labels[0]); ++i) {
        if (!g_theme.grid_labels[i].id[0]) break;
        if (strcmp(g_theme.grid_labels[i].id, activity_id) == 0) return g_theme.grid_labels[i].label;
    }
    return fallback;
}

bool theme_keyword_icon(const char *keyword, char *out, size_t len) {
    if (!g_theme.dir[0] || !keyword || !keyword[0]) return false;
    char path[160];
    snprintf(path, sizeof(path), "%s/icons/%s_small.png", g_theme.dir, keyword);
    if (!readable(path)) return false;
    snprintf(out, len, "%s", path);
    return true;
}

bool theme_item_icon(const char *directory, const char *id, char *out, size_t len) {
    if (!g_theme.dir[0] || !id || !id[0] ||
        id[strspn(id, "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_-")]) return false;
    char path[160];
    int n = snprintf(path, sizeof(path), "%s/%s/%s.png", g_theme.dir, directory, id);
    if (n < 0 || (size_t)n >= sizeof(path) || (size_t)n >= len || !readable(path)) return false;
    memcpy(out, path, (size_t)n + 1);
    return true;
}

const char *theme_stock_path(const char *path, char *buf, size_t len) {
    if (!g_theme.dir[0] || !path) return path;
    int n;
    if (strncmp(path, STOCK_ASSET_PREFIX, sizeof(STOCK_ASSET_PREFIX) - 1) == 0) {
        n = snprintf(buf, len, "%s/stock/%s", g_theme.dir, path + sizeof(STOCK_ASSET_PREFIX) - 1);
    } else if (strncmp(path, CUSTOM_ASSET_PREFIX, sizeof(CUSTOM_ASSET_PREFIX) - 1) == 0) {
        if (!g_prefer_theme_icons && readable(path)) return path;
        const char *name = path + sizeof(CUSTOM_ASSET_PREFIX) - 1;
        if (!name[0] || strchr(name, '/') || strcmp(name, ".") == 0 || strcmp(name, "..") == 0) return path;
        n = snprintf(buf, len, "%s/custom/%s", g_theme.dir, name);
    } else return path;
    return n >= 0 && (size_t)n < len && readable(buf) ? buf : path;
}
