/* Screen state for the host and WebAssembly builds of the remote renderer. */
#ifndef REMOTE_RENDER_STATE_H
#define REMOTE_RENDER_STATE_H

#include "remote_state.h"

typedef struct {
    const char *language;
    int settings_page;
    const char *root;    /* directory laid out like the remote's filesystem */
    const char *view;    /* activities|menu|hint|link|commands|devices|device (the device at select)|ha-groups|ha-areas (the Home Assistant groups, by domain or area)|ha-group (the group at select)|ha-slider (a Home Assistant device, its slider held at 60 %)|ha-options (the options of its first select)|ha-device (one with the sample states)|settings|pairing|unpair|unpair-asking|unpair-no-answer|unpair-anyway|not-paired|switching|switching-step|switching-failed|switching-ask|power-off|ota|sync|help-loading|help-list|help-list-sent|help-list-silent|help-no-list|help-wait|help-question|help-done|sleep|sleep-on */
    const char *theme;   /* theme name (a directory under /data/themes), or "classic" */
    int grid_size;
    int home_footer;
    const char *layout;  /* home layout: list, grid or carousel; the theme's when unset or "theme" */
    const char *icons;   /* activity icon directory on the remote's filesystem, or "classic" */
    const char *active;  /* running activity ID */
    const char *font_size; /* normal|large|xlarge */
    const char *menu_size; /* the same for the menus; NULL: as font_size */
    int select;
    int battery;
    bool usb;
    bool charging;
    int battery_display; /* BATTERY_DISPLAY_*, 0 the icon */
    bool no_hub;
    int link_loss;       /* percent of link reports and Hub replies lost; 0 shows four bars */
    bool hub_silent;     /* the link is up but the Hub doesn't answer */
    int sync_done, sync_total;
    int minutes;         /* clock shown in the status bar, minutes after midnight */
    int scroll;          /* home pages or a list dragged this many pixels (carousel: sideways); positive shows the previous page or rows */
    int list_top;        /* with has_list_top: a list scrolled this many pixels down, within its ends */
    bool has_list_top;
    const char *ui_state; /* reported command states (RF_MSG_UI_STATE), comma separated: "bN=on",
                             "bN=off" for button entry N, "dD.C=on" for command C of device D;
                             "on45" is on at 45 % */
    int skin;            /* the remote's skin id (0x64 the Ultimate, 0x70 the 950); 0 unknown, drawn as the Elite */
    const char *receiver; /* LEVEL/MODE/SIGNAL[/INPUT] of the running activity's last device, as if the volume keys reached it (LEVEL "muted" too) */
    const char *np_state;
    const char *np_device;
    const char *np_title;
    const char *np_artist;
    const char *np_app;
    int np_elapsed;
    int np_duration;
    int np_volume;
    bool np_muted;
    int np_shuffle;       /* -1 unknown, 0 off, 1 on */
    const char *np_repeat;/* off|one|all */
    const char *np_controls; /* comma-separated control names */
    const char *np_cover; /* path to a local PNG copied into /tmp/media_covers/<hash>.png */
} render_options_t;

/* Loads config and assets from o->root and sets up the state o describes */
void render_load(const render_options_t *o);
/* All activity icon keywords on one screen, drawn with the firmware's primitives */
void render_keyword_sheet(const char *title, const char *icons);
/* Converts g_backbuffer to 8-bit RGB (channels 3) or RGBA (channels 4) at (ox, oy) of a canvas cw wide */
void render_copy_out(uint8_t *canvas, int cw, int ox, int oy, int channels);

#endif
