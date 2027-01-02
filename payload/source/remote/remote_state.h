#ifndef HARMONY_REMOTE_STATE_H
#define HARMONY_REMOTE_STATE_H

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <ctype.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <pthread.h>
#include <time.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <sys/reboot.h>
#include <stdarg.h>
#ifdef __linux__ /* the host and WebAssembly renderer builds have no device headers */
#include <linux/input.h>
#include <linux/fb.h>
#endif

#include "cJSON.h"
#include "rf_label.h"
#include "rf_proto.h"
#include "font_aa.h"
#include "remote_theme.h"
#include "harmony_version.h"
#include "remote_stock_icons.h"
#include "remote_i18n.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FB_DEV                  "/dev/fb0"
#define FB_BLANK_SYSFS          "/sys/class/graphics/fb0/blank"
#define BACKLIGHT_SYSFS         "/sys/class/backlight/ap3156_backlight/brightness"
#define BTN_LED_SYSFS           "/sys/class/leds/tps6507x:white/brightness"
#define BTN_LED_MAX_SYSFS       "/sys/class/leds/tps6507x:white/max_brightness"
#define BTN_EVENT_DEV           "/dev/input/event0"
#define GYRO_EVENT_DEV          "/dev/input/event1"
#define TOUCH_EVENT_DEV         "/dev/input/event2"
#define HAPTIC_DEV              "/dev/drv2605"   /* the TI DRV2605 haptic driver */
#define GYRO_DATA_RATE_SYS      "/sys/bus/i2c/devices/1-0019/data_rate"
#define GYRO_INT1_THRESHOLD_SYS "/sys/bus/i2c/devices/1-0019/int1_threshold"
#define GYRO_INT1_DURATION_SYS  "/sys/bus/i2c/devices/1-0019/int1_duration"
/* Stock LIS3DH setup (hops/init.lua setAccel, kernel platform data). data_rate is a raw CTRL_REG1
 * byte, not Hz: the driver stores (CTRL_REG1 & 0x0F) | value. 0x30 = ODR 25 Hz, 0 = power down.
 * The INT1 motion threshold is in 16 mg steps (+-2 g), the duration in 1/ODR steps. */
#define GYRO_DATA_RATE_ON       0x30
#define GYRO_INT1_THRESHOLD     10
#define GYRO_INT1_DURATION      3
#define GYRO_XYZ_SYS            "/sys/bus/i2c/devices/1-0019/xyz"
#define RFSPI_DEV               "/dev/rfspi"
#define ACTIVITY_JSON_FILE        "/data/activities.json"
#define RF_CONFIG_FILE            "/data/remote_rf_config.json"
#define SETTINGS_CONFIG_FILE      "/data/remote_settings.conf"
#define FORCE_SYNC_FILE           "/data/force_sync"

#define FB_WIDTH            240
#define FB_HEIGHT           320
#define FB_SIZE             (FB_WIDTH * FB_HEIGHT * 2)

/* Colours come from the theme's palette (remote_theme.h); these names are the roles' older
   names, kept so the drawing code reads as before */
#define RGB_BLACK           (g_theme.pal.on_accent)
#define RGB_BG              (g_theme.pal.bg)
#define RGB_CARD            (g_theme.pal.card)
#define RGB_CARD_SEL        (g_theme.pal.card_sel)
#define RGB_CARD_BORDER     (g_theme.pal.card_border)
#define RGB_WHITE           (g_theme.pal.text)
#define RGB_TEXT_MUTED      (g_theme.pal.text_muted)
#define RGB_CYAN            (g_theme.pal.accent)
#define RGB_TEAL            (g_theme.pal.accent)
#define RGB_GREEN           (g_theme.pal.success)
#define RGB_RED             (g_theme.pal.danger)
#define RGB_YELLOW          (g_theme.pal.warning)
#define RGB_BLUE            (g_theme.pal.info)
#define RGB_HEADER          (g_theme.pal.header)
#define RGB_DIVIDER         (g_theme.pal.divider)

/* Text is drawn with the theme's fonts */
#define g_font_main         (*g_theme.font_main)
#define g_font_title        (*g_theme.font_title)

enum { HOME_LAYOUT_THEME = 0, HOME_LAYOUT_LIST, HOME_LAYOUT_GRID, HOME_LAYOUT_CAROUSEL, HOME_LAYOUT_COUNT };
enum { ACTIVITY_ORDER_YOURS = 0, ACTIVITY_ORDER_MOST_USED };

/* UI Views */
typedef enum {
    VIEW_ACTIVITIES = 0,
    VIEW_DEVICES,
    VIEW_SETTINGS,
    VIEW_PAIRING,
    VIEW_NOT_PAIRED,
    VIEW_DEVICE_BROWSER, /* all Hub devices, then one device's commands */
    VIEW_NUMPAD,         /* the running activity's number pad, right of its commands */
    VIEW_FAVORITES,      /* the running activity's 3x4 favorites grid */
    VIEW_GESTURES,       /* the running activity's gesture screen, pulled up from its commands */
    VIEW_PAGE_2,         /* the activity list's further pages: only pages of ui_top_nav_pages(), never */
    VIEW_PAGE_3,         /* g_current_view, which is VIEW_ACTIVITIES on all (ui_current_page()) */
    VIEW_PAGE_4,
    VIEW_APP,            /* the app of a remote plugin as a main page (remote_plugin_app.c) */
    VIEW_COUNT
} ui_view_t;

_Static_assert(VIEW_PAGE_4 - VIEW_PAGE_2 + 2 == RF_ACT_PAGES_MAX, "a view for each page of the activity list");
/* Which page of the activity list a view is, -1 none */
static inline int home_page_index(int view) {
    return view == VIEW_ACTIVITIES ? 0 : view >= VIEW_PAGE_2 && view <= VIEW_PAGE_4 ? view - VIEW_PAGE_2 + 1 : -1;
}
static inline ui_view_t home_page_view(int index) {
    return index > 0 ? (ui_view_t)(VIEW_PAGE_2 + index - 1) : VIEW_ACTIVITIES;
}
#define TOP_NAV_MAX (RF_ACT_PAGES_MAX + 6) /* ui_top_nav_pages(): the pages of the activity list, an app, the
                                              activity, its number pad and favourites, devices, settings */

typedef enum {
    SETTINGS_VIEW_CATEGORIES = 0,
    SETTINGS_VIEW_ACTIVITIES,
    SETTINGS_VIEW_DISPLAY,
    SETTINGS_VIEW_TOUCH,
    SETTINGS_VIEW_POWER,
    SETTINGS_VIEW_SYSTEM,
    SETTINGS_VIEW_UPDATE,
    SETTINGS_VIEW_FACTORY_RESET,
    SETTINGS_VIEW_REBOOT,
    SETTINGS_VIEW_SUSPEND,
    SETTINGS_VIEW_HOME_LAYOUT,
    SETTINGS_VIEW_THEME_SCHEDULE,
    SETTINGS_VIEW_THEME_PICKER,
    SETTINGS_VIEW_IR_LEARN,      /* System > Learn infrared (remote_ui_ir_learn.c) */
    SETTINGS_VIEW_RADIO,         /* System > Faster radio (remote_radio.h) */
    SETTINGS_VIEW_HOME_STYLE,
    SETTINGS_VIEW_HOME_GRID,
    SETTINGS_VIEW_ACTIVITY_GRID,
    SETTINGS_VIEW_ROW_HEIGHT,
    SETTINGS_VIEW_TEXT_SIZE,     /* Display > Text size */
    SETTINGS_VIEW_COUNT
} settings_subview_t;


/* Activity item */
typedef struct {
    char id[32];
    char name[48];
    char type_str[24];
    char icon_path[128];
    uint8_t page;         /* its page of the list, 0.. without a gap: a page of the Hub, else 0 Watch, 1 Music */
} activity_item_t;

#undef MAX_ACTIVITIES
#define MAX_ACTIVITIES    RF_MAX_ACTIVITIES
#define MAX_RF_ACTIVITIES RF_MAX_ACTIVITIES
#define MAX_RF_DEVICES    RF_MAX_DEVICES
#define MAX_RF_BUTTONS    RF_BUTTON_LIST_MAX   /* rf_proto.h: the most a push can carry */
#define MAX_RF_STEPS      RF_STEP_LIST_MAX
/* PwrOff, the Hub's start/stop and Help keys (RF_BUTTON_TRIGGERS_MAX, 15), then its Sleep Timer keys */
#define MAX_ACT_TRIGGERS  (1 + 15 + RF_SLEEP_TRIGGERS_MAX)
#define MAX_CONFIRM_KEYS  RF_CONFIRM_KEYS_MAX /* rf_proto.h: the Hub sends no more */

typedef struct {
    char id[13];
    char name[RF_NAME_SIZE];
    char icon[24];
    uint16_t icon_id;
    uint8_t dev_count;            /* devices the activity uses, from RF_MSG_ACT_DEVICES_CHUNK */
    uint8_t devs[MAX_RF_DEVICES]; /* indexes into g_rf_devices */
    uint8_t swipe_order;          /* packed RF_ACT_PAGE_* order, 0 for the stock order */
    uint8_t ui_flags;             /* RF_ACT_FLAG_* | RF_ACT_START_* */
    uint16_t nav_keys[RF_NAV_ROLE_COUNT]; /* its physical navigation keys (RF_ACT_FLAG_NAV_KEYS), 0 none */
    char start_app[RF_PLUGIN_ID_MAX + 1]; /* the app it opens with (RF_MSG_ACT_APP), "" none */
} rf_activity_t;

typedef struct {
    char id[8];
    char name[RF_NAME_SIZE];
    char icon[24];
    uint16_t icon_id;
} rf_device_t;

/* Device command names pushed by the Hub, for browsing devices on the remote: room for every
 * command the Hub can push (a one-byte command index for each of MAX_RF_DEVICES devices). With
 * 512, a config of a few large devices lost the commands of the last devices without a word:
 * the remote acknowledged every name and dropped the ones past the table. */
#define MAX_RF_DEV_CMDS (MAX_RF_DEVICES * 256)
typedef struct {
    uint8_t dev_idx;  /* index into g_rf_devices */
    uint8_t cmd_idx;  /* index into the device's commands on the Hub */
    uint16_t icon_id; /* stock id or custom id (0x8000 set) from RF_MSG_DEVICE_CMD_ICONS; 0 = none */
    uint8_t flags;    /* RF_BTN_FLAG_ICON_ONLY | RF_BTN_FLAG_CONFIRM */
    char name[23];
    uint8_t ui_state; /* RF_MSG_UI_STATE: RF_UI_STATE_*; RF_UI_STATE_UNKNOWN (0) draws nothing */
    uint8_t ui_level; /* 0..100, or RF_UI_LEVEL_NONE */
} rf_dev_cmd_t;

typedef struct {
    char context_id[13];  /* activity context ID, e.g. "53591842" or "-1" */
    char label[RF_BUTTON_LABEL_SIZE];       /* short button label */
    uint8_t context_type; /* RF_CTYPE_HARD_KEY / RF_CTYPE_SCREEN_BTN / RF_CTYPE_FAVORITE */
    uint8_t action_type;  /* 1=device_cmd, 2=activity_start, 3=activity_stop */
    uint8_t btn_index;    /* index in activity screen_buttons / favorites */
    uint8_t width;        /* RF_BTN_WIDTH_FULL / _HALF / _THIRD */
    uint8_t icon_only;    /* 1 = hide text label */
    uint8_t confirm;      /* 1 = require second tap/press to execute */
    uint8_t has_long;     /* 1 = button has a longPress binding */
    uint8_t has_double;   /* 1 = button has a doublePress binding */
    char icon_key[24];    /* optional icon key / function id / semantic name */
    uint16_t icon_id;     /* RF_MSG_BUTTON_ICON: a stock icon id, or a custom one (0x8000 set); 0 = none */
    uint8_t ui_state;     /* RF_MSG_UI_STATE: RF_UI_STATE_*; RF_UI_STATE_UNKNOWN (0) draws nothing */
    uint8_t ui_level;     /* 0..100, or RF_UI_LEVEL_NONE */
} rf_button_t;

typedef struct {
    char ctx[13];
    uint16_t code;
    bool off;             /* RF_CONFIRM_KEY_OFF: ctx overrides a confirm of the "-1" fallback */
} rf_confirm_key_t;

typedef struct {
    char act_id[12];
    uint8_t step_idx;
    uint8_t total_steps;
    uint16_t delay_ms;
    char name[32];
    uint8_t warm_dev; /* a Warmup step: 1 + index into g_rf_devices of the device it waits for */
} rf_act_step_t;

typedef struct {
    char button_name[16];
    uint16_t rf_key_code;
    uint8_t atype; /* 0x02 = start, 0x03 = stop, 0x04 = Help (target_act_id: its activity) */
    char target_act_id[12];
} activity_trigger_btn_t;

typedef struct {
    uint8_t percent;
    uint8_t charging;
    uint16_t voltage_mv;
    char powersource[16];
} remote_battery_info_t;

/* Log levels */
#define LOG_LEVEL_ERR   0
#define LOG_LEVEL_WARN  1
#define LOG_LEVEL_INFO  2
#define LOG_LEVEL_DEBUG 3

/* Shared Globals */
extern ui_view_t g_current_view;
extern settings_subview_t g_settings_subview;
extern bool g_no_screen_mode;
extern int g_log_level;

extern volatile bool g_rf_link_connected;
extern volatile int g_pairing_state;
extern uint8_t g_paired_hub_addr[4];
extern uint8_t g_remote_own_addr[4];
/* Where the unpair of the pairing screen stands. The pairing goes only once the Hub confirmed, or
 * when the user says so twice after it did not answer (remote_rf.c) */
typedef enum {
    UNPAIR_OFF = 0,
    UNPAIR_CONFIRM,   /* asks whether to unpair */
    UNPAIR_ASKING,    /* the Hub is asked; goes on when the user leaves the screen */
    UNPAIR_NO_ANSWER, /* nothing was deleted: try again, or unpair anyway */
    UNPAIR_FORCE      /* asks whether to unpair without the Hub */
} unpair_step_t;
extern volatile unpair_step_t g_unpair_step;
/* One of the three questions is on the screen */
static inline bool unpair_prompt_open(void) {
    return g_unpair_step == UNPAIR_CONFIRM || g_unpair_step == UNPAIR_NO_ANSWER || g_unpair_step == UNPAIR_FORCE;
}

extern bool g_update_config_available;
extern bool g_update_ota_available;
extern uint8_t g_hub_config_version;
extern char g_hub_ota_version[16];

extern activity_item_t g_activities[MAX_ACTIVITIES];
extern int g_activity_count;
extern int g_selected_activity;
extern char g_active_activity_id[32];
extern char g_active_activity_name[48];
extern bool g_initial_sync_received;

/* What the receiver on the volume keys reports (RF_MSG_RECEIVER_INFO). The texts are the
 * reporter's own, so neither the Hub nor the remote knows a brand. */
typedef struct {
    bool shown;          /* the volume device reports something */
    bool muted;
    uint8_t percent;     /* 0..100, RF_RCV_NO_VOLUME when only the texts are known */
    char device_id[8];   /* the device the Hub picked for the volume keys */
    char level[12];      /* the receiver's own scale ("45.5", "-34 dB"); empty: the percentage */
    char mode[24];       /* sound mode: "A.F.D. Multi", "Stereo" */
    char signal[24];     /* incoming format: "Dolby D+ 5.1" */
    char input[24];      /* the selected input's name on the Hub: "TV" */
} remote_receiver_t;
extern remote_receiver_t g_receiver;

/* Now Playing session (RF_MSG_NOW_PLAYING, docs/NOW_PLAYING_DESIGN.md sections 6-8). */
typedef struct {
    uint8_t state;                  /* RF_NP_STOPPED / _PLAYING / _PAUSED */
    uint8_t repeat;                 /* RF_NP_REPEAT_* */
    uint8_t gen;                    /* track generation from Hub */
    uint8_t flags;                  /* RF_NP_F_* */
    uint8_t volume;                 /* 0..100 (valid when flags & RF_NP_F_VOLUME) */
    uint16_t controls;              /* bits 0..12 (media_control.h) */
    uint32_t elapsed_s;
    uint32_t duration_s;
    uint64_t updated_ms;            /* monotonic ms when elapsed_s was stored */
    uint8_t cover_bytes[8];
    char cover_hex[17];             /* 16 lowercase hex chars, or "" */
    char device_id[RF_NP_ID_LEN + 1];
    char title[RF_NP_TEXT_MAX + 1];
    char artist[RF_NP_TEXT_MAX + 1];
    char app[RF_NP_APP_MAX + 1];
    uint64_t err_until_ms;          /* transient feedback when 0x48 fails/times out */
    bool cmd_failed;
} remote_now_playing_t;
extern remote_now_playing_t g_now_playing;
extern bool g_np_auto_open;         /* optional setting, off by default (Section 8.2) */

void rf_np_fold_text(char *dst, size_t dst_sz, const char *src);
int rf_np_has_unrenderable(const char *s);
void rf_handle_now_playing_frame(const rf_frame_t *f);
void rf_now_playing_clear(void);
void rf_np_on_activity_sync(const char *act_id, uint8_t sync_state);
int rf_send_media_control(uint8_t control, uint8_t act_flags, int32_t value);
void rf_np_note_control_ack(uint8_t seq, uint8_t status);
void rf_np_tick_control(uint64_t now_ms);
void rf_np_reset_for_tests(void);

int np_matching_dev_idx(const rf_activity_t *act);
bool np_has_session(void);
bool np_view_visible(void);
uint32_t np_current_elapsed_s(void);
void np_format_time(uint32_t sec, char *out, size_t sz);
void np_draw_mini_status(int x, int cy, uint16_t col, uint8_t state);
void np_draw_dock_bar(int x, int y, int w, int h, bool has_receiver);
void np_draw_hero_card(const rf_activity_t *act, int x, int card_y, int card_bot, int np_dev_idx);
void ui_now_playing_open(void);
void ui_now_playing_close(void);
bool ui_now_playing_active(void);
void ui_now_playing_render(void);
bool ui_now_playing_touch_down(int x, int y);
bool ui_now_playing_touch_move(int x, int y);
bool ui_now_playing_touch_up(int x, int y);
bool ui_now_playing_tap(int x, int y);
bool ui_now_playing_key(uint16_t rf_code);
void receiver_track(void);
int receiver_strip_h(void);
void render_receiver_strip(void);
bool receiver_strip_hit(int x, int y);
bool receiver_row_is(const char *device_id);
void receiver_level_text(char *out, size_t sz);
int draw_receiver_level(int right, int cy, const font_aa_t *font);
int receiver_level_width(const font_aa_t *font);
void receiver_detail_text(char *out, size_t sz, const font_aa_t *font, int max_w);

extern int g_selected_device_cmd;
extern int g_numpad_sel; /* the number pad key the rocker and OK act on */
extern rf_activity_t g_rf_activities[MAX_RF_ACTIVITIES];
extern int g_rf_activity_count;
/* The Hub's pages of the activity list (RF_MSG_ACT_PAGE), none: Watch and Music */
typedef struct { char name[RF_ACT_PAGE_NAME_SIZE]; uint32_t activities; } rf_act_page_t;
extern rf_act_page_t g_rf_act_pages[RF_ACT_PAGES_MAX];
extern int g_rf_act_page_count;
extern const char *g_home_page_names[RF_ACT_PAGES_MAX]; /* of activity_item_t.page, with pages of the Hub */
/* The Hub's groups of the device list (RF_MSG_DEV_GROUP), those with a device here; index: the group's place */
typedef struct { char name[RF_DEV_GROUP_NAME_SIZE]; uint32_t devices; uint16_t icon_id; } rf_dev_group_t;
extern rf_dev_group_t g_rf_dev_groups[RF_DEV_GROUPS_MAX];
extern int g_rf_dev_group_count;
extern rf_device_t g_rf_devices[MAX_RF_DEVICES];
extern int g_rf_device_count;
extern rf_dev_cmd_t g_rf_dev_cmds[MAX_RF_DEV_CMDS];
extern int g_rf_dev_cmd_count;
extern int g_browse_dev;
extern int g_browse_sel;
extern int g_browse_ha;
extern int g_browse_ha_group;
extern bool g_ha_group_by_area;
void store_rf_dev_cmd(uint8_t dev_idx, uint8_t cmd_idx, const char *name);
extern rf_button_t g_rf_buttons[MAX_RF_BUTTONS];
extern int g_rf_button_count;
extern rf_act_step_t g_rf_steps[MAX_RF_STEPS];
extern int g_rf_step_count;

extern uint8_t g_config_version;
extern uint8_t g_remote_slot;
extern bool g_has_hub_config;
extern uint8_t g_tx_seq;

extern volatile bool g_is_switching_activity;
extern char g_switching_target_id[16];
extern char g_switching_target_name[48];
extern uint64_t g_switching_start_ms;
extern uint32_t g_switching_total_ms;
/* The Hub announced the shown switch (RF_ACT_SYNC_STARTING): its end notice closes the switch
 * screen, whatever activity it names */
extern volatile bool g_switch_hub_started;
/* When the Hub last said a switch runs (start notice or mid-switch query answer) */
extern volatile uint64_t g_switch_hub_heard_ms;

extern volatile bool g_is_syncing_config;
extern uint64_t g_sync_start_ms;
extern uint64_t g_sync_last_packet_ms;
extern uint64_t g_sync_failed_ms;         /* when last config sync stalled, for retry backoff */
extern int g_sync_chunk_count;
extern int g_sync_total;                  /* chunk frames in this push, from CONFIG_END clear; 0 if unknown */
extern pthread_mutex_t g_sync_lock;

/* Smart backoff: 10s if we already have a working config, 3s if unconfigured */
static inline bool sync_backoff_active(uint64_t now_ms) {
    if (g_sync_failed_ms == 0) return false;
    uint64_t backoff_duration = g_has_hub_config ? 10000 : 3000;
    return (now_ms - g_sync_failed_ms < backoff_duration);
}

extern volatile bool g_is_ota_updating;
extern uint64_t g_ota_start_ms;
extern volatile uint64_t g_ota_last_packet_ms;
extern uint32_t g_ota_total_bytes;
extern uint32_t g_ota_received_bytes;
extern uint16_t g_ota_total_chunks;
extern uint16_t g_ota_received_chunks;
extern FILE *g_ota_file;
/* The OTA receive state (g_ota_file, OTA mode) belongs to the RF thread's frame handlers, which
 * hold this lock; the main loop's 60 s timeout takes it too before it closes the transfer */
extern pthread_mutex_t g_ota_lock;

extern FILE *g_icon_rx_file;
extern uint32_t g_icon_rx_bytes;
extern uint32_t g_icon_rx_tot_bytes;
extern uint16_t g_icon_rx_chunks;
extern uint8_t g_icon_rx_type;
extern char g_icon_rx_id[32];

extern int g_selected_category;
extern int g_selected_sub_item;
extern int g_factory_reset_stage;
extern uint64_t g_suspend_countdown_start_ms;
extern int g_selected_pair_opt;
extern bool g_touch_enabled;
/* The old Physical Button Nav switch (RF_NAV_KEYS_LEGACY): the rocker and home control keys
 * (rf_nav_legacy_key()) drive the screen in every context. Set by an older Hub, or by a config.ini
 * written before the keys were per activity. */
extern bool g_physical_nav_enabled;
/* RF_NAV_KEYS_PER_ACTIVITY: each activity's own navigation keys (rf_activity_t.nav_keys), and
 * g_off_nav_keys with no activity running */
extern bool g_nav_keys_per_activity;
/* true while handle_navigation_key() acts: a confirmation armed then was armed by a key */
extern bool g_nav_key_input;
/* the pending activity switch or power off was armed by a key, not a tap: its prompt names the
 * key that selects (activity_confirm_prompt()) */
extern bool g_confirm_by_key;
extern uint16_t g_off_nav_keys[RF_NAV_ROLE_COUNT];
extern bool g_cap_buttons_enabled;
/* Local interface preference; never changes RF command mappings. */
extern bool g_home_key_activities;
extern bool g_original_home_activities;

/* Switching interfaces keeps each Home destination, including its own default. */
static inline bool home_opens_activities(void) {
    return g_theme.footer_navigation ? g_original_home_activities : g_home_key_activities;
}
extern int g_haptic_ms;
/* Touch > Breadcrumbs: the row last chosen on each Settings page stays lit after a touch.
 * g_settings_crumbs holds that row + 1 per page (0: none chosen yet). */
extern bool g_breadcrumbs;
extern signed char g_settings_crumbs[SETTINGS_VIEW_COUNT];
extern int g_touch_sensitivity;
extern uint64_t g_last_switch_completed_ms;
extern char g_last_switch_target_id[16];

extern activity_trigger_btn_t g_act_triggers[MAX_ACT_TRIGGERS];
extern int g_act_trigger_count;

extern bool g_gyro_enabled;
extern int g_deep_standby_min;
extern int g_btn_backlight_mode;
extern int g_btn_backlight_level;
enum { BATTERY_DISPLAY_ICON, BATTERY_DISPLAY_PERCENT, BATTERY_DISPLAY_FILLED, BATTERY_DISPLAY_LEVEL, BATTERY_DISPLAY_COUNT };
extern int g_battery_display;
enum { CLOCK_FORMAT_24H, CLOCK_FORMAT_12H, CLOCK_FORMAT_COUNT };
extern int g_clock_format;
extern bool g_clean_wake;
extern bool g_theme_auto;
extern bool g_prefer_theme_icons;
/* Display → Snap to rows: Original's footer grid comes to rest with whole rows showing */
extern bool g_snap_rows;
extern char g_theme_day[32], g_theme_night[32], g_theme_manual[32];
extern int g_night_start_hour;
extern int g_night_end_hour;
extern int g_timeout_seconds;
extern int g_brightness_val;
extern bool g_confirm_activity;
extern int g_home_grid;
#define ACTIVITY_GRID_THEME (-1)
extern int g_activity_grid;      /* RF_GRID_DEFAULT uses the mapped command widths; ACTIVITY_GRID_THEME until one is chosen */
static inline int activity_grid(void) { return g_activity_grid == ACTIVITY_GRID_THEME ? g_theme.activity_grid : g_activity_grid; }
/* The choices of ui_activity_grids (remote_ui_devices.c) and the list */
static inline bool activity_grid_known(int grid) {
    return (grid >= RF_GRID_DEFAULT && grid <= RF_GRID_3X5) || grid == RF_GRID_2X4 || grid == RF_GRID_2X5;
}
extern int g_home_footer;
extern int g_tile_style;
extern int g_home_layout;            /* HOME_LAYOUT_*: the theme's, or the user's choice */
extern char g_app_page[17];         /* the id of the app that is a main page, "" none */
extern bool g_activity_pages;        /* pages instead of one activity list: the Hub's, else Watch and Music */
extern int g_activity_order;         /* ACTIVITY_ORDER_*: the web UI's order, or most used first */
extern int g_font_size;              /* RF_FONT_NORMAL / _LARGE / _XLARGE */
/* The text size of Settings, pairing and the menu, kept on the remote only. Until the user sets one
 * (-1) it follows g_font_size. */
extern int g_menu_font_size;
/* The menus have one size more than the activities, whose size the Hub keeps too */
enum { MENU_FONT_XXLARGE = RF_FONT_XLARGE + 1, MENU_FONT_COUNT };
static inline int menu_font_size(void) { return g_menu_font_size < 0 ? g_font_size : g_menu_font_size; }
enum { ROW_SIZE_NORMAL, ROW_SIZE_LARGE, ROW_SIZE_XLARGE, ROW_SIZE_COUNT };
extern int g_row_size;               /* ROW_SIZE_*: height added to list rows and screen buttons */
extern bool g_numpad_enabled;        /* global RF remote number pad enable */
extern bool g_key_ack_enabled;       /* Task 2.13: ACK + 1 retry on RF_MSG_BUTTON_PRESS */
extern int g_fav_sel;                /* selected cell in VIEW_FAVORITES */
extern rf_confirm_key_t g_confirm_keys[MAX_CONFIRM_KEYS];
extern int g_confirm_key_count;
extern int g_confirm_pending_idx;
extern bool g_confirm_restart; /* the pending activity confirm came from a long press: a restart (#534) */
extern uint64_t g_confirm_pending_deadline_ms;
/* Outside the RF code space so OK cannot resolve this as a physical key. */
enum { CONFIRM_TILE_OFF = -1 };
bool power_tile_pending(uint64_t now);
void power_tile_arm(uint64_t deadline);
extern int g_confirm_pending_rf_code;
extern uint64_t g_confirm_pending_rf_deadline_ms;
extern uint8_t g_confirm_pending_btn_ctype;
extern int g_confirm_pending_btn_idx;
extern uint64_t g_confirm_pending_btn_deadline_ms;
extern bool g_settings_dirty;

extern remote_battery_info_t g_battery_info;
extern bool g_screen_on;
extern bool g_usb_connected;

extern volatile bool g_screen_dirty;
extern char g_notice_msg[64];
extern uint64_t g_notice_until_ms;
/* Low 32 bits of the monotonic ms until which the charging page shows after docking, 0 when off.
   The power manager thread sets it, so it is one word wide. */
extern volatile uint32_t g_charging_page_until_ms;

extern uint64_t g_act_key_down_ms;   /* Activities key press time, 0 when released */
extern bool g_act_key_long_fired;    /* the current press already opened the menu */
extern bool g_menu_open;
extern int g_menu_sel;
extern bool g_key_hint_pending;      /* show the one-time Activities/Devices/Off key hint */
extern bool g_link_panel_open;       /* RF link details, opened from the status bar indicator */

extern volatile bool g_running;
extern int g_fb_fd;
extern uint16_t *g_fb_mem;
extern size_t g_fb_size;
extern int g_btn_fd;
extern int g_touch_fd;
extern int g_gyro_fd;
extern int g_rf_fd;
extern int g_rf_open_errno; /* why the radio did not open at the start (rf_open_device); 0: it did */
extern time_t g_last_activity_time;
extern uint64_t s_last_blank_time_ms;
extern uint64_t s_last_wake_ms;
extern uint64_t s_last_reconnect_ms;
extern volatile uint64_t g_last_hub_frame_ms;
extern bool g_debug_logging;
#define g_power_debug g_debug_logging
extern pthread_mutex_t g_render_mutex;
extern pthread_mutex_t g_rf_write_mutex;
extern uint8_t g_rf_pm; /* CC2544 power mode, in byte 1 of every frame sent (RF_PM_ACTIVE / RF_PM_TRANSFER) */

extern int g_touch_cur_x;
extern int g_touch_cur_y;
extern int g_touch_down_x;
extern int g_touch_down_y;
extern bool g_touch_is_down;
extern bool g_touch_need_down_latch;
extern uint64_t g_touch_down_ms;

/* Utility / helper functions */
uint64_t get_monotonic_ms(void);
/* Monotonic time plus the time spent suspended to RAM (what CLOCK_BOOTTIME gives on newer
 * kernels): for intervals that must count the suspend, such as the battery's rest and report
 * timing and the time since the screen blanked. Watchdog, idle and transfer timers stay on
 * get_monotonic_ms(). */
uint64_t get_boot_ms(void);
uint64_t get_wall_ms(void);
/* remote_ui's output file (the supervisor starts it with stdout and stderr there; /tmp is RAM)
 * and its size limit: past it the file is renamed to <path>.1 (replacing the older one) and a new
 * one is started, so the two never hold more than twice the limit */
#define REMOTE_UI_LOG "/tmp/remote_ui.log"
/* REMOTE_UI_LOG_MAX lives in harmony_limits.h. */
/* Rotates path as above when stdout is that file and it is past max_bytes; true when rotated */
bool remote_log_rotate(const char *path, long max_bytes);
extern volatile uint64_t g_suspended_ms;
#define REMOTE_SUSPEND_GAP_MAX_MS (14ULL * 24 * 3600 * 1000)
/* The time a suspend lasted, from the wall and monotonic clocks read before and after it;
 * 0 when the wall clock went backwards or jumped further than a suspend can last */
uint64_t remote_suspend_gap_ms(uint64_t wall_before, uint64_t mono_before, uint64_t wall_after, uint64_t mono_after);
uint64_t get_monotonic_us(void);

/* Milliseconds from then to now, 0 if then is later. Timestamps written by another thread (the RF
 * receiver stamps each frame) can be a few ms newer than a now_ms read earlier, and the unsigned
 * difference would wrap to a huge age. */
static inline uint64_t ms_since(uint64_t now_ms, uint64_t then_ms) {
    return now_ms > then_ms ? now_ms - then_ms : 0;
}

/* Copies at most n-1 bytes and always terminates (nothing is written when n is 0). strncpy did
 * the same where it was used (the buffers are zeroed), but newer compilers warn that it may cut
 * the string. */
static inline void copy_str(char *dst, size_t n, const char *src) {
    if (!dst || n == 0) return;
    size_t l = src ? strnlen(src, n - 1) : 0;
    if (l) memcpy(dst, src, l);
    dst[l] = '\0';
}

/* Files the renderer and config loader read are opened through remote_fs_path(). On the
   remote g_fs_root is empty; the host renderer points it at a directory laid out like the
   remote's filesystem. */
extern const char *g_fs_root;
const char *remote_fs_path(const char *path, char *buf, size_t len);
bool is_remote_paired(void);
void reset_idle_timer(void);
void show_notice(const char *msg, int duration_ms);
void log_remote_debug(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#define log_power_debug log_remote_debug
bool has_configured_activities(void);
bool remote_activity_running(void);
/* whether a key asks for a second press: in the device the remote browses, else in the activity */
bool rf_key_requires_confirm(uint16_t rf_code);
/* the same in the activity (or its "-1" fallback) only: for keys that act on activities */
bool rf_activity_key_requires_confirm(uint16_t rf_code);
bool activity_numpad_enabled(void);
/* The key (RF code) that does a navigation role (RF_NAV_ROLE_*) now: the running activity's, or
 * the no-activity keys. With the touch screen off, and in the views of nav_keys_local_view(), every
 * role has a key this model has: its old Physical Button Nav key (rf_nav_legacy_key()) when the
 * remote has it and no other role does, else a key of the D-pad, OK and Back. */
uint16_t nav_role_key(int role);
/* The role the key (RF code) does now, -1 for none: then it goes to the Hub. With the touch screen off,
 * the Back key goes back when no role has it; in the views of nav_keys_local_view() the D-pad and OK
 * do their role too. */
int nav_role_of_key(uint16_t rf_code);
/* Settings, Pairing and "Remote not paired": the keys drive them whatever the configuration, as they
 * are the way back from a wrong one */
bool nav_keys_local_view(void);
/* whether the context has navigation keys of its own (the old switch counts): the screen then
 * shows a selection the keys move */
bool nav_keys_active(void);
/* The name of a physical key (RF code) as the remote shows it in "Press ... to confirm" */
const char *nav_key_label(uint16_t rf_code);
/* the page the running activity opens on, RF_ACT_START_* (startPage in the remote map); the
   caller falls back to the commands when that page is off */
uint8_t activity_start_page(void);
/* the app the running activity opens with (startApp in the remote map), "" none */
const char *activity_start_app(void);
uint8_t activity_swipe_order(void);
bool activity_favorites_enabled(void);
bool activity_favorites_icon_only(void);
int get_active_btn_count(uint8_t ctype);
/* The reported state of the running activity's button (RF_MSG_UI_STATE): RF_UI_STATE_* and its
 * level (0..100 or RF_UI_LEVEL_NONE); RF_UI_STATE_UNKNOWN when there is none */
uint8_t get_active_btn_ui_state(uint8_t ctype, int filtered_idx, uint8_t *out_level);
/* RF_MSG_UI_STATE payload: applied when it belongs to the config held (payload[0]); 0, or -1
 * for a frame of another config version or one that does not hold together. Any thread. */
int apply_ui_state(const uint8_t *payload, uint8_t len);
int get_active_btn_item(uint8_t ctype, int filtered_idx, char *out_label, size_t label_len, uint8_t *out_btn_index, uint8_t *out_atype, char *out_icon, size_t icon_len, uint16_t *out_icon_id, uint8_t *out_width, uint8_t *out_icon_only, uint8_t *out_confirm);
int get_active_dev_cmd_count(void);
int get_active_dev_cmd_item(int filtered_idx, char *out_label, size_t label_len, uint8_t *out_btn_index, uint8_t *out_atype, char *out_icon, size_t icon_len, uint16_t *out_icon_id);

/* Stored Star (364) and Home (102) touch-key bindings pushed via RF_MSG_TOUCH_KEY_BIND (0x50). */
#define TOUCH_KEYS_FILE "/data/harmony/touch_keys.cfg"
#define TOUCH_KEY_DEFAULT_DOUBLE_MS 280
#define TOUCH_KEY_LONG_MS 500
#define TOUCH_KEY_HUB_TIMEOUT_MS 350
#define TOUCH_KEY_FETCH_MS 25 /* in that wait: a frame that fetches the ACK (RF_MSG_FETCH) this often */

typedef struct {
    uint8_t action;                       /* RF_TK_* */
    uint8_t page;                         /* RF_PAGE_* when action == RF_TK_PAGE */
    char app[RF_PLUGIN_ID_MAX + 1];       /* NUL-terminated app id when action == RF_TK_APP */
} touch_key_stage_t;

typedef struct {
    uint8_t present;                      /* 1 when a binding or hub_handled rule exists */
    uint8_t hub_handled;                  /* 1 when the whole key (short press) goes to the Hub */
    uint16_t double_ms;                   /* 0 = default TOUCH_KEY_DEFAULT_DOUBLE_MS */
    touch_key_stage_t stages[RF_TOUCH_STAGE_COUNT];
} touch_key_entry_t;

void remote_touch_keys_set_file(const char *path);
void remote_touch_keys_load(void);
void remote_touch_keys_clear(void);
bool remote_touch_keys_on_frame(const rf_frame_t *f);
/* Returns true if a binding exists for (key_idx, act_id) and copies it into *out. */
bool remote_touch_keys_lookup(uint8_t key_idx, const char *act_id, touch_key_entry_t *out);

#ifdef __cplusplus
}
#endif

#endif /* HARMONY_REMOTE_STATE_H */
