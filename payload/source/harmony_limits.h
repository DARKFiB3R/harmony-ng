#ifndef HARMONY_LIMITS_H
#define HARMONY_LIMITS_H

/* Single source of truth for arbitrary software limits across Hub, hub_rf, hub_btstack,
 * hub_fetch, and remote_ui.
 *
 * Override precedence (highest wins):
 *   1. Explicit compiler -D flags (e.g. EXTRA_CFLAGS in harmony-ng-linux's build.sh)
 *   2. Per-platform header named by -DHARMONY_LIMITS_OVERRIDE="/path/to/limits.h"
 *   3. Defaults below (Hub baseline + *_LARGE tier gated on /data total > 1 GiB)
 *
 * Hard wire-protocol, hardware, and structural ceilings are marked HARMONY_HARD_* and
 * enforced with _Static_assert below: overriding a limit past its hard ceiling fails
 * the build immediately instead of silently truncating or corrupting wire frames. */

#include <stddef.h>
#include <stdint.h>

#ifdef HARMONY_LIMITS_OVERRIDE
#include HARMONY_LIMITS_OVERRIDE
#endif

/* ============================================================================
 * 0. Hard wire-protocol, hardware, and structural ceilings (do not raise)
 * ============================================================================ */
#define HARMONY_HARD_RF_MAX_ACTIVITIES   32     /* RF_MSG_ACT_PAGE 32-bit LE bitmask */
#define HARMONY_HARD_RF_BUTTON_LIST_MAX  255    /* 1-byte entry index */
#define HARMONY_HARD_RF_CMD_MAX          255    /* 1-byte command index per device */
#define HARMONY_HARD_RF_ICON_MAX_BYTES   16384  /* RF icon ceiling; larger is useless on remote */
#define HARMONY_HARD_RF_ACT_PAGES_MAX    4      /* VIEW_PAGE_4 - VIEW_PAGE_2 + 2 */
#define HARMONY_HARD_RF_ACT_PAGE_NAME    20     /* 19 UTF-8 bytes + NUL in 25 B frame */
#define HARMONY_HARD_RF_DEV_GROUP_NAME   19     /* 18 UTF-8 bytes + NUL in 25 B frame */
#define HARMONY_HARD_MAX_ACTIVITY_STEPS  255    /* struct activity_step.parent is uint8_t */
#define HARMONY_HARD_REMOTE_SLOT_MAX     6      /* CC2544 pipes 1..6 */
#define HARMONY_HARD_REMOTE_PNG_W        240    /* Juniper LCD width */
#define HARMONY_HARD_REMOTE_PNG_H        320    /* Juniper LCD height */
#define HARMONY_HARD_PASSWORD_BYTES      128    /* Digest HA1 256-byte scratch buffer */

/* ============================================================================
 * 1. Storage-tier threshold (gated on /data total capacity > 1 GiB)
 * ============================================================================ */
#ifndef STORAGE_LARGE_THRESHOLD_BYTES
#define STORAGE_LARGE_THRESHOLD_BYTES    (1024ULL * 1024ULL * 1024ULL) /* 1 GiB */
#endif

/* ============================================================================
 * 2. Core configuration & inventory
 *    Hub commands per device are unbounded (bounded only by config file size);
 *    RF remotes keep the 1-byte HARMONY_HARD_RF_CMD_MAX (255) wire ceiling.
 * ============================================================================ */
#ifndef MAX_IR_DEVICES
#define MAX_IR_DEVICES                   96
#endif
#ifndef MAX_ACTIVITIES
#define MAX_ACTIVITIES                   32     /* issue #1307; non-RF builds may raise > 32 */
#endif
#ifndef MAX_ACTIVITY_STEPS
#define MAX_ACTIVITY_STEPS               64
#endif
#ifndef MAX_INPUT_TARGETS
#define MAX_INPUT_TARGETS                8
#endif
#ifndef CONFIG_FILE_MAX_BYTES
#define CONFIG_FILE_MAX_BYTES            1000000
#endif
#ifndef CONFIG_FILE_MAX_BYTES_LARGE
#define CONFIG_FILE_MAX_BYTES_LARGE      4000000    /* over 32 MB of RAM and > 1 GiB of storage */
#endif
#ifndef CONFIG_DEVICES_READ_MAX_BYTES
#define CONFIG_DEVICES_READ_MAX_BYTES    (4 * 1024 * 1024)
#endif
#ifndef CONFIG_DEVICES_READ_MAX_BYTES_LARGE
#define CONFIG_DEVICES_READ_MAX_BYTES_LARGE (8 * 1024 * 1024)
#endif
#ifndef CONFIG_ACTIVITIES_READ_MAX_BYTES
#define CONFIG_ACTIVITIES_READ_MAX_BYTES (2 * 1024 * 1024)
#endif
#ifndef CONFIG_ACTIVITIES_READ_MAX_BYTES_LARGE
#define CONFIG_ACTIVITIES_READ_MAX_BYTES_LARGE (4 * 1024 * 1024)
#endif
#ifndef CONFIG_SETTINGS_READ_MAX_BYTES
#define CONFIG_SETTINGS_READ_MAX_BYTES   (64 * 1024)
#endif
#ifndef CONFIG_MQTT_READ_MAX_BYTES
#define CONFIG_MQTT_READ_MAX_BYTES       (64 * 1024)
#endif
#ifndef CONFIG_USERS_READ_MAX_BYTES
#define CONFIG_USERS_READ_MAX_BYTES      (64 * 1024)
#endif

/* ============================================================================
 * 3. Custom icons (per-icon size is hard-capped at 16 KB for remote screens;
 *    count and total bytes scale with >1 GiB storage)
 * ============================================================================ */
#ifndef CUSTOM_ICON_MIN_BYTES
#define CUSTOM_ICON_MIN_BYTES            4096
#endif
#ifndef CUSTOM_ICON_MAX_BYTES
#define CUSTOM_ICON_MAX_BYTES            HARMONY_HARD_RF_ICON_MAX_BYTES /* 16384 hard cap */
#endif
#ifndef CUSTOM_ICONS_MIN_COUNT
#define CUSTOM_ICONS_MIN_COUNT           16
#endif
#ifndef CUSTOM_ICONS_MAX_COUNT
#define CUSTOM_ICONS_MAX_COUNT           128
#endif
#ifndef CUSTOM_ICONS_MAX_COUNT_LARGE
#define CUSTOM_ICONS_MAX_COUNT_LARGE     2048
#endif
#ifndef CUSTOM_ICONS_MIN_TOTAL
#define CUSTOM_ICONS_MIN_TOTAL           (128 * 1024)
#endif
#ifndef CUSTOM_ICONS_MAX_TOTAL
#define CUSTOM_ICONS_MAX_TOTAL           (512 * 1024)
#endif
#ifndef CUSTOM_ICONS_MAX_TOTAL_LARGE
#define CUSTOM_ICONS_MAX_TOTAL_LARGE     (32 * 1024 * 1024)
#endif
#ifndef CUSTOM_ICONS_MAX_TOTAL_HARD
#define CUSTOM_ICONS_MAX_TOTAL_HARD      (64 * 1024 * 1024)
#endif
#ifndef CUSTOM_ICONS_TMP_MIRROR_MAX
#define CUSTOM_ICONS_TMP_MIRROR_MAX      (512 * 1024) /* avoid filling /tmp RAM on Hubs */
#endif
#ifndef CUSTOM_ICON_REGISTRY_MAX_BYTES
#define CUSTOM_ICON_REGISTRY_MAX_BYTES   (256 * 1024)
#endif
#ifndef CUSTOM_ICON_REGISTRY_MAX_BYTES_LARGE
#define CUSTOM_ICON_REGISTRY_MAX_BYTES_LARGE (2 * 1024 * 1024)
#endif
#ifndef ICON_UNPACK_RESERVE_KB
#define ICON_UNPACK_RESERVE_KB           8192
#endif
#ifndef PROXY_FETCH_MAX_BYTES
#define PROXY_FETCH_MAX_BYTES            (2 * 1024 * 1024)
#endif
#ifndef PROXY_FETCH_MAX_MS
#define PROXY_FETCH_MAX_MS               20000  /* the whole download */
#endif

/* ============================================================================
 * 4. Remote & RF-dependent limits
 * ============================================================================ */
#ifndef RF_MAX_ACTIVITIES
#define RF_MAX_ACTIVITIES                32     /* issue #1307; capped by RF_MSG_ACT_PAGE */
#endif
#ifndef RF_MAX_DEVICES
#define RF_MAX_DEVICES                   32
#endif
#ifndef RF_LEGACY_MAX_DEVICES
#define RF_LEGACY_MAX_DEVICES            16
#endif
#ifndef RF_BUTTON_LIST_MAX
#define RF_BUTTON_LIST_MAX               HARMONY_HARD_RF_BUTTON_LIST_MAX
#endif
#ifndef RF_CONFIRM_KEYS_MAX
#define RF_CONFIRM_KEYS_MAX              64
#endif
#ifndef RF_BUTTON_TRIGGERS_MAX
#define RF_BUTTON_TRIGGERS_MAX           15
#endif
#ifndef RF_STEP_LIST_MAX
#define RF_STEP_LIST_MAX                 64
#endif
#ifndef RF_WARMUP_STEPS_MAX
#define RF_WARMUP_STEPS_MAX              4  /* Warmup steps per start sequence (one per device, longest first) */
#endif
#ifndef RF_ACT_PAGES_MAX
#define RF_ACT_PAGES_MAX                 HARMONY_HARD_RF_ACT_PAGES_MAX
#endif
#ifndef RF_ACT_PAGE_NAME_SIZE
#define RF_ACT_PAGE_NAME_SIZE            HARMONY_HARD_RF_ACT_PAGE_NAME
#endif
#ifndef RF_DEV_GROUPS_MAX
#define RF_DEV_GROUPS_MAX                16     /* groups of a touchscreen remote's device list */
#endif
#ifndef RF_DEV_GROUP_NAME_SIZE
#define RF_DEV_GROUP_NAME_SIZE           HARMONY_HARD_RF_DEV_GROUP_NAME
#endif
#ifndef RF_NAME_SIZE
#define RF_NAME_SIZE                     40
#endif
#ifndef RF_BUTTON_LABEL_SIZE
#define RF_BUTTON_LABEL_SIZE             65  /* 64 UTF-8 bytes, up to 32 Hebrew letters */
#endif
#ifndef RF_VALUE_MAX
#define RF_VALUE_MAX                     72
#endif
#ifndef RF_PLUGIN_LIST_MAX
#define RF_PLUGIN_LIST_MAX               64
#endif
#ifndef RF_PICTURE_KEYS_MAX
#define RF_PICTURE_KEYS_MAX              400
#endif
#ifndef RF_CMDSTATE_MAX_TARGETS
#define RF_CMDSTATE_MAX_TARGETS          256
#endif
#ifndef RF_FIX_MAX
#define RF_FIX_MAX                       32  /* entries of a list */
#endif
#ifndef RF_PENDING_LIST_MAX
#define RF_PENDING_LIST_MAX              20  /* changes in the status, the others are counted */
#endif
#ifndef RF_PENDING_JSON_MAX
#define RF_PENDING_JSON_MAX              2560  /* bytes of the list in the status */
#endif
#ifndef RF_STATUS_JSON_MAX
#define RF_STATUS_JSON_MAX               (8192 + RF_PENDING_JSON_MAX)  /* 6 slots and the changes to push */
#endif
#ifndef RF_READ_ERRORS_MAX
#define RF_READ_ERRORS_MAX               50
#endif
#ifndef RF_SCREEN_TIMEOUT_MIN
#define RF_SCREEN_TIMEOUT_MIN            5
#endif
#ifndef RF_SCREEN_TIMEOUT_MAX
#define RF_SCREEN_TIMEOUT_MAX            600
#endif
#ifndef RF_QUEUE_SIZE
#define RF_QUEUE_SIZE                    64
#endif
#ifndef REMOTE_MAP_FILE_MAX
#define REMOTE_MAP_FILE_MAX              (256 * 1024)
#endif
#ifndef REMOTE_MAP_OLD_READ_MAX
#define REMOTE_MAP_OLD_READ_MAX          500000
#endif
#ifndef REMOTE_UI_LOG_MAX
#define REMOTE_UI_LOG_MAX                (512 * 1024)
#endif
#ifndef CMDSTATE_FILE_MAX
#define CMDSTATE_FILE_MAX                (256 * 1024)
#endif
#ifndef RF_VERSION_FILE_MAX
#define RF_VERSION_FILE_MAX              1200  /* with ha_pages */
#endif

/* Remote plugin package limits */
#ifndef RPKG_MAX_FILES
#define RPKG_MAX_FILES                   160
#endif
#ifndef RPKG_MAX_UNPACKED
#define RPKG_MAX_UNPACKED                (8u * 1024u * 1024u)
#endif
#ifndef RPKG_MAX_DEPTH
#define RPKG_MAX_DEPTH                   4
#endif
#ifndef RPKG_MAX_JSON
#define RPKG_MAX_JSON                    (64 * 1024)
#endif
#ifndef RPKG_MAX_LOCALE
#define RPKG_MAX_LOCALE                  (8 * 1024)
#endif
#ifndef RPKG_MAX_FONT
#define RPKG_MAX_FONT                    (512 * 1024)
#endif
#ifndef RPKG_MEMORY_KB_MAX
#define RPKG_MEMORY_KB_MAX               16384
#endif
#ifndef RPKG_MEMORY_KB_DEFAULT
#define RPKG_MEMORY_KB_DEFAULT           4096
#endif
#ifndef RPKG_PERMISSIONS_MAX
#define RPKG_PERMISSIONS_MAX             24
#endif
#ifndef RPKG_PLUGINS_MAX
#define RPKG_PLUGINS_MAX                 8
#endif
#ifndef RPLUGIN_DATA_RESERVE
#define RPLUGIN_DATA_RESERVE             (4u * 1024u * 1024u)
#endif
#ifndef RPLUGIN_TMP_RESERVE
#define RPLUGIN_TMP_RESERVE              (2u * 1024u * 1024u)
#endif

/* ============================================================================
 * 5. RAM / CPU-dependent limits
 * ============================================================================ */
#ifndef ORCH_MAX_STEPS
#define ORCH_MAX_STEPS                   (MAX_ACTIVITY_STEPS * 2)
#endif
#ifndef MAX_HTTP_CLIENT_THREADS
#define MAX_HTTP_CLIENT_THREADS          8
#endif
#ifndef HTTP_MAX_CLIENTS
#define HTTP_MAX_CLIENTS                 32
#endif
#ifndef HTTP_BODY_MAX
#define HTTP_BODY_MAX                    (64 * 1024)
#endif
#ifndef HTTP_BODY_MAX_LARGE
#define HTTP_BODY_MAX_LARGE              (2 * 1024 * 1024 - 1)
#endif
#ifndef HTTP_BODY_MAX_LARGE_BIG
#define HTTP_BODY_MAX_LARGE_BIG          (4 * 1024 * 1024 - 1)
#endif
#ifndef HTTP_BODY_MAX_SEALED
#define HTTP_BODY_MAX_SEALED             (3 * 1024 * 1024 - 1)  /* on every storage: GIST_FILE_MAX and hub_fetch take no more */
#endif
#ifndef STATIC_CACHE_MAX_ENTRIES
#define STATIC_CACHE_MAX_ENTRIES         64
#endif
#ifndef STATIC_CACHE_MAX_SIZE
#define STATIC_CACHE_MAX_SIZE            (384 * 1024)
#endif
#ifndef STATIC_CACHE_MAX_TOTAL
#define STATIC_CACHE_MAX_TOTAL           (512 * 1024)
#endif
#ifndef STATIC_CACHE_SMALL_FILE
#define STATIC_CACHE_SMALL_FILE          (64 * 1024)
#endif
#ifndef STATIC_CACHE_SMALL_TOTAL
#define STATIC_CACHE_SMALL_TOTAL         (256 * 1024)
#endif
#ifndef WS_MAX_CLIENTS
#define WS_MAX_CLIENTS                   16
#endif
#ifndef WS_TXQ_MAX_BYTES
#define WS_TXQ_MAX_BYTES                 (256 * 1024)
#endif
#ifndef MAX_CHILDREN
#define MAX_CHILDREN                     16
#endif
#ifndef TMP_RAM_MARGIN
#define TMP_RAM_MARGIN                   (2 * 1024 * 1024)
#endif
#ifndef PLUGIN_LOG_MAX_BYTES
#define PLUGIN_LOG_MAX_BYTES             (256 * 1024)
#endif
#ifndef SEAL_ITERATIONS_MAX
#define SEAL_ITERATIONS_MAX              5000000
#endif
#ifndef MQTT_BUF_SIZE
#define MQTT_BUF_SIZE                    4096
#endif
#ifndef MQTT_MAX_PACKET
#define MQTT_MAX_PACKET                  (64 * 1024)
#endif
#ifndef MQTT_MAX_SUBS
#define MQTT_MAX_SUBS                    32
#endif
#ifndef DEVICE_STATE_MAX_PROBES
#define DEVICE_STATE_MAX_PROBES          32
#endif
#ifndef DS_MAX_PLUGIN_REPORTERS
#define DS_MAX_PLUGIN_REPORTERS          32
#endif
#ifndef HUB_EVENTS_MAX_SINKS
#define HUB_EVENTS_MAX_SINKS             8
#endif
#ifndef HUB_EVENTS_RING
#define HUB_EVENTS_RING                  64
#endif
#ifndef MAX_HOST_CONNS
#define MAX_HOST_CONNS                   4
#endif
#ifndef BTI_HOSTS_MAX
#define BTI_HOSTS_MAX                    64
#endif
#ifndef BT_DEV_CACHE_SZ
#define BT_DEV_CACHE_SZ                  32
#endif

/* ============================================================================
 * 6. Storage-tier backup / plugin / IR / gateway / auth / policy limits
 * ============================================================================ */
#ifndef PLUGIN_FLASH_RESERVE
#define PLUGIN_FLASH_RESERVE             (256 * 1024)
#endif
#ifndef PLUGIN_UPLOAD_MAX_BYTES
#define PLUGIN_UPLOAD_MAX_BYTES          (1024 * 1024)
#endif
#ifndef FETCH_ARCHIVE_MAX_BYTES
#define FETCH_ARCHIVE_MAX_BYTES          (1024 * 1024)
#endif
#ifndef FETCH_FILE_MAX_BYTES
#define FETCH_FILE_MAX_BYTES             (512 * 1024)
#endif
#ifndef FETCH_SMALL_MAX_BYTES
#define FETCH_SMALL_MAX_BYTES            (256 * 1024)
#endif
#ifndef MAX_PLUGIN_META
#define MAX_PLUGIN_META                  64
#endif
#ifndef MAX_LEFTOVERS
#define MAX_LEFTOVERS                    32
#endif
#ifndef PLUGIN_TAKERS_MAX
#define PLUGIN_TAKERS_MAX                16
#endif
#ifndef PLUGIN_ON_DEMAND_MAX_RUN_S
#define PLUGIN_ON_DEMAND_MAX_RUN_S       120
#endif
#ifndef GW_STORAGE_MAX
#define GW_STORAGE_MAX                   16384
#endif
#ifndef BACKUP_FILE_READ_MAX
#define BACKUP_FILE_READ_MAX             2000000
#endif
#ifndef BACKUP_FILE_READ_MAX_LARGE
#define BACKUP_FILE_READ_MAX_LARGE       4000000
#endif
#ifndef BACKUP_EXPORT_DEVICES_MAX
#define BACKUP_EXPORT_DEVICES_MAX        4000000
#endif
#ifndef BACKUP_EXPORT_DEVICES_MAX_LARGE
#define BACKUP_EXPORT_DEVICES_MAX_LARGE  8000000
#endif
#ifndef BT_KEYS_MAX
#define BT_KEYS_MAX                      200000
#endif
#ifndef BT_KEYS_MAX_LARGE
#define BT_KEYS_MAX_LARGE                (512 * 1024)
#endif
#ifndef GIST_FILE_MAX
#define GIST_FILE_MAX                    (3 * 1024 * 1024)  /* a sealed backup as hub_fetch takes it, with room */
#endif
#ifndef GIST_AUTO_KEEP
#define GIST_AUTO_KEEP                   10
#endif
#ifndef GIST_MANUAL_MAX
#define GIST_MANUAL_MAX                  10
#endif
#ifndef IR_TABLES_MAX_BYTES
#define IR_TABLES_MAX_BYTES              (256u * 1024u)
#endif
#ifndef IR_LEARNED_MAX
#define IR_LEARNED_MAX                   20  /* the newest ones are kept */
#endif
#ifndef IR_LEARNED_CODE_MAX
#define IR_LEARNED_CODE_MAX              16384  /* hub_rf's limit too (rf_ir_push.c) */
#endif
#ifndef CATALOG_MAX_BYTES
#define CATALOG_MAX_BYTES                (256 * 1024)
#endif
#ifndef REPOS_MAX
#define REPOS_MAX                        8
#endif
#ifndef MAX_HTTP_USERS
#define MAX_HTTP_USERS                   16
#endif
#ifndef MAX_AUTH_SESSIONS
#define MAX_AUTH_SESSIONS                32
#endif
#ifndef HTTP_TOKENS_MAX
#define HTTP_TOKENS_MAX                  64
#endif
#ifndef HTTP_TOKENS_PER_OPERATOR
#define HTTP_TOKENS_PER_OPERATOR         10
#endif
#ifndef HTTP_TOKENS_FILE_MAX
#define HTTP_TOKENS_FILE_MAX             65536
#endif
#ifndef HTTP_TOKENS_WRITES_PER_MIN
#define HTTP_TOKENS_WRITES_PER_MIN       30
#endif
#ifndef MAX_RATE_LIMIT_ENTRIES
#define MAX_RATE_LIMIT_ENTRIES           32
#endif
#ifndef SSH_KEYS_MAX
#define SSH_KEYS_MAX                     32
#endif
#ifndef SSH_KEYS_FILE_MAX
#define SSH_KEYS_FILE_MAX                (64 * 1024)
#endif
#ifndef DEVICE_DELAY_MAX_MS
#define DEVICE_DELAY_MAX_MS              10000
#endif
#ifndef POWER_ON_DELAY_MAX_MS
#define POWER_ON_DELAY_MAX_MS            120000
#endif
#ifndef STEP_DELAY_MAX_MS
#define STEP_DELAY_MAX_MS                120000
#endif
#ifndef PRESS_MIN_REPEATS_MAX
#define PRESS_MIN_REPEATS_MAX            20
#endif
#ifndef MACRO_STEPS_MAX
#define MACRO_STEPS_MAX                  32
#endif
#ifndef DEVICE_LINKS_MAX
#define DEVICE_LINKS_MAX                 16
#endif
#ifndef DEVICE_INPUTS_MAX
#define DEVICE_INPUTS_MAX                32
#endif
#ifndef DEVICE_INPUT_NAME_MAX
#define DEVICE_INPUT_NAME_MAX            63
#endif
#ifndef DEVICE_USER_KEYS_MAX
#define DEVICE_USER_KEYS_MAX             32
#endif
#ifndef HW_HOLD_MAX_MS
#define HW_HOLD_MAX_MS                   10000
#endif
#ifndef HW_MACRO_MAX_ACTIVE
#define HW_MACRO_MAX_ACTIVE              8
#endif
#ifndef HA_MAX_DEVICES
#define HA_MAX_DEVICES                   64
#endif
#ifndef HA_MAX_COMMANDS
#define HA_MAX_COMMANDS                  24
#endif
#ifndef HA_MAX_OPTIONS
#define HA_MAX_OPTIONS                   16
#endif
#ifndef HA_RETIRED_MAX
#define HA_RETIRED_MAX                   256
#endif
#ifndef SLEEP_TIMER_MAX_MINUTES
#define SLEEP_TIMER_MAX_MINUTES          240
#endif
#ifndef STEP_IF_LEVELS
#define STEP_IF_LEVELS                   3
#endif
#ifndef STEP_COND_LEVELS
#define STEP_COND_LEVELS                 3
#endif
#ifndef STEP_COND_LEAVES
#define STEP_COND_LEAVES                 8
#endif
#ifndef STEP_COND_WAIT_MAX_MS
#define STEP_COND_WAIT_MAX_MS            30000
#endif
#ifndef STEP_VERIFY_MIN_MS
#define STEP_VERIFY_MIN_MS               1000
#endif
#ifndef STEP_VERIFY_MAX_MS
#define STEP_VERIFY_MAX_MS               120000
#endif

/* ============================================================================
 * 7. Compile-time safety assertions against hard wire / structural ceilings
 * ============================================================================ */
#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(RF_MAX_ACTIVITIES <= HARMONY_HARD_RF_MAX_ACTIVITIES,
               "RF_MAX_ACTIVITIES exceeds 32-bit RF_MSG_ACT_PAGE bitmask");
_Static_assert(RF_BUTTON_LIST_MAX <= HARMONY_HARD_RF_BUTTON_LIST_MAX,
               "RF_BUTTON_LIST_MAX exceeds 1-byte entry index");
_Static_assert(RF_ACT_PAGES_MAX <= HARMONY_HARD_RF_ACT_PAGES_MAX,
               "RF_ACT_PAGES_MAX exceeds remote VIEW_PAGE slots");
_Static_assert(RF_ACT_PAGE_NAME_SIZE <= HARMONY_HARD_RF_ACT_PAGE_NAME,
               "RF_ACT_PAGE_NAME_SIZE exceeds RF_MSG_ACT_PAGE payload");
_Static_assert(RF_DEV_GROUP_NAME_SIZE <= HARMONY_HARD_RF_DEV_GROUP_NAME,
               "RF_DEV_GROUP_NAME_SIZE exceeds RF_MSG_DEV_GROUP payload");
_Static_assert(RF_MAX_DEVICES <= 32, "RF_MAX_DEVICES exceeds 32-bit RF_MSG_DEV_GROUP bitmask");
_Static_assert(MAX_ACTIVITY_STEPS <= HARMONY_HARD_MAX_ACTIVITY_STEPS,
               "MAX_ACTIVITY_STEPS exceeds uint8_t activity_step.parent");
_Static_assert(CUSTOM_ICON_MAX_BYTES <= HARMONY_HARD_RF_ICON_MAX_BYTES,
               "CUSTOM_ICON_MAX_BYTES must not exceed 16 KB (remote screen limit)");
_Static_assert(HA_MAX_DEVICES <= MAX_IR_DEVICES,
               "HA_MAX_DEVICES must not exceed MAX_IR_DEVICES");
#endif

/* ============================================================================
 * 8. Runtime effective limits
 * ============================================================================ */
/* Only the limits that depend on the running box; the fixed ones are the macros above. */
struct harmony_effective_limits {
    int storage_large;                  /* 1 when /data total capacity > 1 GiB */
    uint64_t storage_total_bytes;       /* statvfs("/data") f_blocks * f_frsize */
    unsigned ram_mb;                    /* 32/64 on Hub, 0 unknown/host */

    size_t config_file_max_bytes;
    size_t config_devices_read_max;
    size_t config_activities_read_max;
    size_t custom_icon_max_bytes;       /* always <= 16384 */
    size_t custom_icon_max_count;
    size_t custom_icon_max_total;
    size_t custom_icon_registry_max;
    size_t backup_file_read_max;
    size_t backup_export_devices_max;
    size_t bt_keys_max;
    size_t http_body_max_large;
};

#ifdef __cplusplus
extern "C" {
#endif

/* Total bytes of /data (fallback "/"), or 0 on error. */
uint64_t platform_storage_total_bytes(void);

/* 1 when total /data capacity is strictly greater than STORAGE_LARGE_THRESHOLD_BYTES (1 GiB). */
int platform_storage_large(void);

/* 1 when /data is on a USB stick: a system U-Boot-NG booted from the stick (harmony.usb= in the
 * kernel arguments), or the old data-on-stick mode until rc.sh converts it. */
int platform_data_on_usb(void);

/* 1 when the custom icon count and total may be raised above the flash defaults: a stick of any
 * size, storage over 1 GiB, or a system of its own (Linux). */
int platform_icon_limits_raisable(void);

/* Fill *out with active runtime limits combining compile-time harmony_limits.h defaults,
 * total /data storage > 1 GiB, Hub RAM class, and optional custom_icon_* user overrides
 * (clamped: custom_icon_max_bytes is always <= 16384). */
void harmony_limits_compute(struct harmony_effective_limits *out,
                            int custom_icon_max_bytes_cfg,
                            int custom_icon_max_count_cfg,
                            int custom_icon_max_total_cfg,
                            unsigned ram_mb);

/* Convenience helper returning the active config_file_max_bytes for the running box. */
size_t harmony_effective_config_max(void);

#ifdef HARMONY_LIMITS_NO_CJSON
/* Skip cJSON declarations in minimal builds that do not link cJSON. */
#else
struct cJSON;
/* Serialize *lim (and optional configured/clamped warnings for custom icon settings)
 * as a newly allocated cJSON object. Caller owns it. */
struct cJSON *harmony_limits_to_json(const struct harmony_effective_limits *lim,
                                     int custom_icon_max_bytes_cfg,
                                     int custom_icon_max_count_cfg,
                                     int custom_icon_max_total_cfg);
#endif

#ifdef __cplusplus
}
#endif

#endif /* HARMONY_LIMITS_H */
