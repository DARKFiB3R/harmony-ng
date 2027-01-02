/* Themes: the palette, fonts, icons, wallpaper and home layout the screens draw with.
   A theme is a directory /data/themes/<name>/; Classic is built in
   and supplies everything a theme leaves out. */
#ifndef HARMONY_REMOTE_THEME_H
#define HARMONY_REMOTE_THEME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "font_aa.h"

#ifdef __cplusplus
extern "C" {
#endif

#define THEME_DIR "/data/themes"

/* How the Settings pages are drawn: each in its own way, all as cards, or all as rows */
enum { MENUS_DEFAULT, MENUS_CARDS, MENUS_ROWS };

/* Colour roles, RGB565 */
typedef struct {
    uint16_t bg;               /* screen background when there is no wallpaper */
    uint16_t card;             /* list card */
    uint16_t card_sel;         /* selected card */
    uint16_t card_border;      /* card border, panel border */
    uint16_t divider;
    uint16_t outline;          /* idle card outline, progress bar frame */
    uint16_t text;
    uint16_t text_muted;
    uint16_t on_accent;        /* glyphs on an accent badge */
    uint16_t accent;           /* selection, highlights */
    uint16_t success;
    uint16_t danger;
    uint16_t danger_dim;       /* idle outline of a destructive item */
    uint16_t warning;
    uint16_t warning_bg;       /* card waiting for a confirmation */
    uint16_t info;
    uint16_t header;           /* overlay header and footer bars */
    uint16_t status_bg;        /* status bar, when the stock toolbar image is missing */
    uint16_t icon_well;        /* square behind a list icon */
    uint16_t icon_well_sel;
    uint16_t icon_well_border;
    uint16_t icon_outline;     /* placeholder drawn when an icon is missing */
} theme_palette_t;

typedef enum { THEME_LAYOUT_LIST = 0, THEME_LAYOUT_GRID, THEME_LAYOUT_CAROUSEL } theme_layout_t;

/* Grid sizes a theme can address: one to three columns by one to five rows */
enum { THEME_GRID_COLS = 3, THEME_GRID_ROWS = 5, THEME_GRID_SIZES = THEME_GRID_COLS * THEME_GRID_ROWS };

/* theme.json "grid_tiles": how one grid size places its icon and label, in pixels */
typedef struct {
    bool set;
    bool label;                /* false: icon only (a tile without an icon still shows its name) */
    uint8_t icon, gap, pad;    /* icon box, space to the label, left inset beside a label */
    uint8_t font;              /* index into the font roles in remote_theme.c */
} theme_tile_t;

typedef struct {
    char name[32];             /* "classic", or the directory name under THEME_DIR */
    char label[24];            /* theme.json "name", shown in Settings */
    char dir[64];              /* asset directory, shared by palettes, empty for Classic */
    theme_palette_t pal;
    const font_aa_t *font_main;
    const font_aa_t *font_title;
    const font_aa_t *font_main_base;
    const font_aa_t *font_title_base;
    const font_aa_t *font_main_large;
    const font_aa_t *font_main_xlarge;
    const font_aa_t *font_main_xxlarge; /* the menus only */
    const font_aa_t *font_title_large;
    const font_aa_t *font_title_xlarge;
    const font_aa_t *key_digits, *key_letters;
    const font_aa_t *font_display;
    const font_aa_t *font_progress; /* Only 0-9 and %, optional on older packages. */
    bool icon_light;          /* subtle light sampled from the activity icon */
    bool glass_controls;      /* flat field, polished keys and status strip */
    theme_layout_t layout;
    bool textured_grid;
    bool grid_active_overlay;
    /* One bit per grid size (theme_grid_index) with its own tile art */
    uint16_t grid_art, grid_art_active;
    theme_tile_t grid_tiles[THEME_GRID_SIZES];
    bool grid_art_outline;
    bool grid_uppercase;
    int grid_icon_offset_y;
    char grid_wide_icons[16][32];
    struct { char id[32], label[48]; } grid_labels[16];
    /* Navigation geometry stays stable across automatic colour changes. */
    bool footer_navigation;
    bool title_left;           /* theme.json "header": "title_left" */
    uint8_t activity_grid;     /* theme.json "activity_grid": RF_GRID_*, for an activity's buttons until the user picks one */
    uint8_t menus;             /* theme.json "menus": MENUS_* */
    bool footer_help;
    bool telephone_keypad;
    bool spacious_list, list_uppercase, wrap_first;
    uint8_t list_pitch, footer_height;
    bool flat_rows;
    bool glass_rows;
    /* Percent of the header colour Original's footer is drawn with over the wallpaper
       (theme.json "footer_opacity", 0-100): 100 is solid; below it the wallpaper shows through */
    uint8_t footer_opacity;
    char wallpaper[96];        /* remote path of the wallpaper; empty: Classic's; "none": pal.bg */
    uint8_t line_art[3];       /* RGB the dark pixels of stock line art are drawn in: near-white on
                                  dark themes, dark on light ones (theme.json "line_art") */
} theme_t;

extern theme_t g_theme;
const char *theme_grid_label(const char *activity_id, const char *fallback);

/* Loads THEME_DIR/<name>/theme.json over Classic; Classic for "classic", an empty name, or a
   theme that can't be read. Reload the config and wallpaper afterwards, since icon paths and
   the wallpaper depend on the theme. */
void theme_load(const char *name);

/* Scales the loaded theme fonts for Normal (0), Large (1), Extra-Large (2) display. */
const font_aa_t *theme_keypad_font(void);
void theme_apply_font_size(int font_size);
const font_aa_t *theme_tile_face(const font_aa_t *base, int extra);

/* Index of a grid size in grid_tiles and the art masks, -1 outside the supported sizes */
int theme_grid_index(int cols, int rows);
/* The theme's placement for a grid size, NULL when it has none */
const theme_tile_t *theme_grid_tile(int cols, int rows);
const font_aa_t *theme_grid_tile_font(const theme_tile_t *tile);
/* The tile image for a grid size: its own art, else the shared grid/tile.png. For the running
   activity's overlay, false when the theme has neither. */
bool theme_tile_art(int cols, int rows, bool active, char *out, size_t len);

/* Selects theme-supplied scoped fonts before drawing the current view. */
void theme_select_fonts(unsigned view, bool inside_device);
/* The menus' main face (menu_font_size()), and both their faces for what is drawn next: nothing
   changes while the menus have no size of their own */
const font_aa_t *theme_menu_font(void);
void theme_select_menu_fonts(void);
/* "menus": "cards": the faces of a card's name and of the smaller line below it, at the menus' size */
const font_aa_t *theme_card_name_font(void);
const font_aa_t *theme_card_value_font(void);
/* Both faces of a page of cards, for what is drawn next */
void theme_select_card_fonts(void);

/* The name of the theme after the current one: Classic, then the themes in THEME_DIR in
   name order */
void theme_next_name(char *out, size_t len);
void theme_next_after(const char *current, char *out, size_t len);
bool theme_available(const char *name);

/* Read palette metadata on entry to the picker. No fonts or images are
 * loaded, and no change is made to the active theme. Caller frees *out. */
typedef struct {
    char name[32], label[24];
    theme_palette_t pal;
} theme_preview_t;
int theme_list_previews(theme_preview_t **out);

/* The theme's icon for an activity keyword: <dir>/icons/<keyword>_small.png, with a large
   version beside it as <keyword>.png. False when the theme has none (Classic draws it). */
bool theme_keyword_icon(const char *keyword, char *out, size_t len);

/* Optional theme artwork keyed by the Hub's activity or device ID. */
bool theme_item_icon(const char *directory, const char *id, char *out, size_t len);

/* The theme replacement under stock/ or custom/, or the original path when absent. */
const char *theme_stock_path(const char *path, char *buf, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* HARMONY_REMOTE_THEME_H */
