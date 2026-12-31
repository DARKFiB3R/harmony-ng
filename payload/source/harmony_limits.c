#include "harmony_limits.h"
#include "platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/sysinfo.h>

#ifndef HARMONY_LIMITS_NO_CJSON
#include "cJSON.h"
#endif

static unsigned detect_ram_mb(void) {
    struct sysinfo si;
    if (sysinfo(&si) != 0 || !si.mem_unit) return 0;
    uint64_t kib = (uint64_t)si.totalram * (uint64_t)si.mem_unit / 1024ULL;
    if (kib >= 24576 && kib <= 32768) return 32;
    if (kib >= 57344 && kib <= 65536) return 64;
    if (kib > 65536) return (unsigned)(kib / 1024ULL);
    return 0;
}

uint64_t platform_storage_total_bytes(void) {
#ifdef TEST_HARNESS
    const char *env = getenv("HARMONY_STORAGE_TOTAL_BYTES");
    if (env && env[0]) {
        char *end = NULL;
        unsigned long long v = strtoull(env, &end, 10);
        if (end && end != env && *end == '\0') return (uint64_t)v;
    }
#endif
    struct statvfs st;
    if (statvfs("/data", &st) != 0) {
        if (statvfs("/", &st) != 0) return 0;
    }
    uint64_t bsz = st.f_frsize ? (uint64_t)st.f_frsize : (uint64_t)st.f_bsize;
    if (!bsz || !st.f_blocks) return 0;
    return (uint64_t)st.f_blocks * bsz;
}

int platform_storage_large(void) {
    return platform_storage_total_bytes() > STORAGE_LARGE_THRESHOLD_BYTES;
}

/* non-empty in the old data-on-stick mode, as http_api_network.c reads it */
#define USB_STORAGE_MARKER "/cache/kernel6/usb-storage"

int platform_data_on_usb(void) {
    struct stat sb;
    if (stat(USB_STORAGE_MARKER, &sb) == 0 && sb.st_size > 0) return 1;
    const char *path = "/proc/cmdline";
#ifdef TEST_HARNESS
    const char *t = getenv("HARMONY_PROC_CMDLINE");
    if (t && t[0]) path = t;
#endif
    char line[1024] = "";
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    if (!fgets(line, sizeof(line), f)) line[0] = '\0';
    fclose(f);
    for (char *p = line; (p = strstr(p, "harmony.usb=")); p++)
        if (p == line || p[-1] == ' ') return 1;
    return 0;
}

int platform_icon_limits_raisable(void) {
    return PLATFORM_OS_MANAGED || platform_storage_large() || platform_data_on_usb();
}

static size_t clamp_size(int val, size_t lo, size_t hi, size_t fallback) {
    if (val <= 0) return fallback;
    size_t s = (size_t)val;
    if (s < lo) return lo;
    if (s > hi) return hi;
    return s;
}

void harmony_limits_compute(struct harmony_effective_limits *out,
                            int custom_icon_max_bytes_cfg,
                            int custom_icon_max_count_cfg,
                            int custom_icon_max_total_cfg,
                            unsigned ram_mb) {
    if (!out) return;
    if (ram_mb == 0) ram_mb = detect_ram_mb();
    uint64_t total = platform_storage_total_bytes();
    int large = total > STORAGE_LARGE_THRESHOLD_BYTES;
    int low_ram = (ram_mb > 0 && ram_mb <= 32);

    out->storage_large = large;
    out->storage_total_bytes = total;
    out->ram_mb = ram_mb;

    /* The config files are parsed whole by several daemons at once: a Hub with 32 MB of RAM keeps
     * the flash limits whatever stick it has. */
    int big = large && !low_ram;
    out->config_file_max_bytes = big ? CONFIG_FILE_MAX_BYTES_LARGE : CONFIG_FILE_MAX_BYTES;
    out->config_devices_read_max = big ? CONFIG_DEVICES_READ_MAX_BYTES_LARGE : CONFIG_DEVICES_READ_MAX_BYTES;
    out->config_activities_read_max = big ? CONFIG_ACTIVITIES_READ_MAX_BYTES_LARGE
                                          : CONFIG_ACTIVITIES_READ_MAX_BYTES;
    out->backup_file_read_max = big ? BACKUP_FILE_READ_MAX_LARGE : BACKUP_FILE_READ_MAX;
    out->backup_export_devices_max = big ? BACKUP_EXPORT_DEVICES_MAX_LARGE : BACKUP_EXPORT_DEVICES_MAX;
    out->http_body_max_large = big ? HTTP_BODY_MAX_LARGE_BIG : HTTP_BODY_MAX_LARGE;
    out->bt_keys_max = large ? BT_KEYS_MAX_LARGE : BT_KEYS_MAX;

    /* Per-icon byte size is ALWAYS capped at 16 KB (HARMONY_HARD_RF_ICON_MAX_BYTES).
     * Users may lower it (4 KB..16 KB), never raise it above 16 KB. */
    out->custom_icon_max_bytes = clamp_size(custom_icon_max_bytes_cfg, CUSTOM_ICON_MIN_BYTES,
                                            CUSTOM_ICON_MAX_BYTES, CUSTOM_ICON_MAX_BYTES);
    /* Count and total: more by default with > 1 GiB, and up to the user on any stick. */
    int more = platform_icon_limits_raisable();
    out->custom_icon_max_count = clamp_size(custom_icon_max_count_cfg, CUSTOM_ICONS_MIN_COUNT,
                                            more ? CUSTOM_ICONS_MAX_COUNT_LARGE : CUSTOM_ICONS_MAX_COUNT,
                                            large ? CUSTOM_ICONS_MAX_COUNT_LARGE : CUSTOM_ICONS_MAX_COUNT);
    out->custom_icon_max_total = clamp_size(custom_icon_max_total_cfg, CUSTOM_ICONS_MIN_TOTAL,
                                            more ? CUSTOM_ICONS_MAX_TOTAL_HARD : CUSTOM_ICONS_MAX_TOTAL,
                                            large ? CUSTOM_ICONS_MAX_TOTAL_LARGE : CUSTOM_ICONS_MAX_TOTAL);
    out->custom_icon_registry_max = more ? CUSTOM_ICON_REGISTRY_MAX_BYTES_LARGE
                                         : CUSTOM_ICON_REGISTRY_MAX_BYTES;
}

size_t harmony_effective_config_max(void) {
    struct harmony_effective_limits lim;
    harmony_limits_compute(&lim, 0, 0, 0, detect_ram_mb());
    return lim.config_file_max_bytes;
}

#ifndef HARMONY_LIMITS_NO_CJSON
struct cJSON *harmony_limits_to_json(const struct harmony_effective_limits *lim,
                                     int custom_icon_max_bytes_cfg,
                                     int custom_icon_max_count_cfg,
                                     int custom_icon_max_total_cfg) {
    cJSON *root = cJSON_CreateObject();
    if (!root || !lim) return root;

    cJSON_AddStringToObject(root, "platform", PLATFORM_NAME);
    cJSON_AddBoolToObject(root, "storage_large", lim->storage_large ? 1 : 0);
    cJSON_AddNumberToObject(root, "storage_total_bytes", (double)lim->storage_total_bytes);
    cJSON_AddNumberToObject(root, "storage_threshold_bytes", (double)STORAGE_LARGE_THRESHOLD_BYTES);
    if (lim->ram_mb) cJSON_AddNumberToObject(root, "ram_mb", (double)lim->ram_mb);

    cJSON *eff = cJSON_CreateObject();
    cJSON_AddNumberToObject(eff, "config_file_max_bytes", (double)lim->config_file_max_bytes);
    cJSON_AddNumberToObject(eff, "config_devices_read_max", (double)lim->config_devices_read_max);
    cJSON_AddNumberToObject(eff, "config_activities_read_max", (double)lim->config_activities_read_max);
    cJSON_AddNumberToObject(eff, "config_settings_read_max", (double)CONFIG_SETTINGS_READ_MAX_BYTES);
    cJSON_AddNumberToObject(eff, "config_mqtt_read_max", (double)CONFIG_MQTT_READ_MAX_BYTES);
    cJSON_AddNumberToObject(eff, "config_users_read_max", (double)CONFIG_USERS_READ_MAX_BYTES);
    cJSON_AddNumberToObject(eff, "remote_map_file_max", (double)REMOTE_MAP_FILE_MAX);
    cJSON_AddNumberToObject(eff, "custom_icon_max_bytes", (double)lim->custom_icon_max_bytes);
    cJSON_AddNumberToObject(eff, "custom_icon_max_count", (double)lim->custom_icon_max_count);
    cJSON_AddNumberToObject(eff, "custom_icon_max_total_bytes", (double)lim->custom_icon_max_total);
    cJSON_AddNumberToObject(eff, "custom_icon_registry_max", (double)lim->custom_icon_registry_max);
    cJSON_AddNumberToObject(eff, "plugin_upload_max_bytes", (double)PLUGIN_UPLOAD_MAX_BYTES);
    cJSON_AddNumberToObject(eff, "fetch_archive_max_bytes", (double)FETCH_ARCHIVE_MAX_BYTES);
    cJSON_AddNumberToObject(eff, "plugin_flash_reserve", (double)PLUGIN_FLASH_RESERVE);
    cJSON_AddNumberToObject(eff, "gw_storage_max", (double)GW_STORAGE_MAX);
    cJSON_AddNumberToObject(eff, "backup_file_read_max", (double)lim->backup_file_read_max);
    cJSON_AddNumberToObject(eff, "backup_export_devices_max", (double)lim->backup_export_devices_max);
    cJSON_AddNumberToObject(eff, "bt_keys_max", (double)lim->bt_keys_max);
    cJSON_AddNumberToObject(eff, "gist_file_max", (double)GIST_FILE_MAX);
    cJSON_AddNumberToObject(eff, "http_body_max_large", (double)lim->http_body_max_large);
    cJSON_AddNumberToObject(eff, "http_body_max_sealed", (double)HTTP_BODY_MAX_SEALED);
    cJSON_AddNumberToObject(eff, "ir_tables_max_bytes", (double)IR_TABLES_MAX_BYTES);
    cJSON_AddNumberToObject(eff, "catalog_max_bytes", (double)CATALOG_MAX_BYTES);
    cJSON_AddNumberToObject(eff, "http_tokens_file_max", (double)HTTP_TOKENS_FILE_MAX);
    cJSON_AddNumberToObject(eff, "ssh_keys_file_max", (double)SSH_KEYS_FILE_MAX);
    cJSON_AddNumberToObject(eff, "max_ir_devices", MAX_IR_DEVICES);
    cJSON_AddNumberToObject(eff, "max_activities", MAX_ACTIVITIES);
    cJSON_AddNumberToObject(eff, "rf_max_activities", RF_MAX_ACTIVITIES);
    cJSON_AddNumberToObject(eff, "rf_max_devices", RF_MAX_DEVICES);
    cJSON_AddNumberToObject(eff, "rf_cmd_max", HARMONY_HARD_RF_CMD_MAX);
    cJSON_AddNumberToObject(eff, "rf_button_list_max", RF_BUTTON_LIST_MAX);
    cJSON_AddNumberToObject(eff, "rf_act_pages_max", RF_ACT_PAGES_MAX);
    cJSON_AddNumberToObject(eff, "rf_act_page_name_bytes", (RF_ACT_PAGE_NAME_SIZE - 1));
    cJSON_AddNumberToObject(eff, "rf_dev_groups_max", RF_DEV_GROUPS_MAX);
    cJSON_AddNumberToObject(eff, "rf_dev_group_name_bytes", (RF_DEV_GROUP_NAME_SIZE - 1));
    cJSON_AddNumberToObject(eff, "max_activity_steps", MAX_ACTIVITY_STEPS);
    cJSON_AddNumberToObject(eff, "max_input_targets", MAX_INPUT_TARGETS);
    cJSON_AddNumberToObject(eff, "ha_max_devices", HA_MAX_DEVICES);
    cJSON_AddNumberToObject(eff, "ha_max_commands", HA_MAX_COMMANDS);
    cJSON_AddNumberToObject(eff, "ha_max_options", HA_MAX_OPTIONS);
    cJSON_AddNumberToObject(eff, "max_http_users", MAX_HTTP_USERS);
    cJSON_AddNumberToObject(eff, "max_auth_sessions", MAX_AUTH_SESSIONS);
    cJSON_AddNumberToObject(eff, "macro_steps_max", MACRO_STEPS_MAX);
    cJSON_AddNumberToObject(eff, "device_delay_max_ms", DEVICE_DELAY_MAX_MS);
    cJSON_AddNumberToObject(eff, "step_delay_max_ms", STEP_DELAY_MAX_MS);
    cJSON_AddNumberToObject(eff, "hw_hold_max_ms", HW_HOLD_MAX_MS);
    cJSON_AddNumberToObject(eff, "sleep_timer_max_minutes", SLEEP_TIMER_MAX_MINUTES);
    cJSON_AddNumberToObject(eff, "step_cond_leaves", STEP_COND_LEAVES);
    cJSON_AddNumberToObject(eff, "step_cond_wait_max_ms", STEP_COND_WAIT_MAX_MS);
    cJSON_AddItemToObject(root, "effective", eff);

    cJSON *hard = cJSON_CreateObject();
    cJSON_AddNumberToObject(hard, "rf_max_activities", HARMONY_HARD_RF_MAX_ACTIVITIES);
    cJSON_AddNumberToObject(hard, "rf_button_list_max", HARMONY_HARD_RF_BUTTON_LIST_MAX);
    cJSON_AddNumberToObject(hard, "rf_cmd_max", HARMONY_HARD_RF_CMD_MAX);
    cJSON_AddNumberToObject(hard, "rf_icon_max_bytes", HARMONY_HARD_RF_ICON_MAX_BYTES);
    cJSON_AddNumberToObject(hard, "rf_act_pages_max", HARMONY_HARD_RF_ACT_PAGES_MAX);
    cJSON_AddNumberToObject(hard, "rf_act_page_name_bytes", HARMONY_HARD_RF_ACT_PAGE_NAME - 1);
    cJSON_AddNumberToObject(hard, "rf_dev_group_name_bytes", HARMONY_HARD_RF_DEV_GROUP_NAME - 1);
    cJSON_AddNumberToObject(hard, "max_activity_steps", HARMONY_HARD_MAX_ACTIVITY_STEPS);
    cJSON_AddNumberToObject(hard, "remote_slot_max", HARMONY_HARD_REMOTE_SLOT_MAX);
    cJSON_AddItemToObject(root, "hard_ceilings", hard);

    cJSON *cfg = cJSON_CreateObject();
    cJSON_AddNumberToObject(cfg, "custom_icon_max_bytes", custom_icon_max_bytes_cfg);
    cJSON_AddNumberToObject(cfg, "custom_icon_max_count", custom_icon_max_count_cfg);
    cJSON_AddNumberToObject(cfg, "custom_icon_max_total_bytes", custom_icon_max_total_cfg);
    cJSON_AddItemToObject(root, "configured", cfg);

    cJSON *warnings = cJSON_CreateArray();
    if (custom_icon_max_bytes_cfg > HARMONY_HARD_RF_ICON_MAX_BYTES) {
        cJSON_AddItemToArray(warnings, cJSON_CreateString(
            "custom_icon_max_bytes exceeds 16384; clamped to 16384 (remote screen limit)"));
    }
    if (custom_icon_max_count_cfg > (int)lim->custom_icon_max_count) {
        cJSON_AddItemToArray(warnings, cJSON_CreateString(
            "custom_icon_max_count exceeds what this storage allows; clamped"));
    }
    if (custom_icon_max_total_cfg > (int)lim->custom_icon_max_total) {
        cJSON_AddItemToArray(warnings, cJSON_CreateString(
            "custom_icon_max_total_bytes exceeds what this storage allows; clamped"));
    }
#if MAX_ACTIVITIES > RF_MAX_ACTIVITIES
    cJSON_AddItemToArray(warnings, cJSON_CreateString(
        "max_activities exceeds rf_max_activities; RF remotes sync only the first ones"));
#endif
    cJSON_AddItemToObject(root, "warnings", warnings);

    return root;
}
#endif
