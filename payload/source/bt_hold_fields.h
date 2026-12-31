/*
 * bt_hold_fields.h — per-device Bluetooth HID tap hold duration (docs/API.md 3.2):
 * btKeyHoldMs (10 to 1000 ms, default 40 ms). Shared by hub_daemon (device-save,
 * config sanitize) and hub_btstack (bt_identity.c) as static inline so each gets its own copy.
 */
#ifndef HUB_BT_HOLD_FIELDS_H
#define HUB_BT_HOLD_FIELDS_H

#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>

#include "cJSON.h"

#define HUB_BT_KEY_HOLD_MS_DEFAULT 40
#define HUB_BT_KEY_HOLD_MS_MIN     10
#define HUB_BT_KEY_HOLD_MS_MAX     1000

/* A btKeyHoldMs field: 1 and the value in [MIN, MAX], 0 when absent, null or "" (remove, default
 * applies), -1 when it cannot be used (wrong type, fraction, or out of range). */
static inline int hub_bt_key_hold_json(const cJSON *j, uint16_t *out) {
    if (!j || cJSON_IsNull(j)) return 0;
    if (cJSON_IsNumber(j)) {
        double d = j->valuedouble;
        if (!(d >= HUB_BT_KEY_HOLD_MS_MIN && d <= HUB_BT_KEY_HOLD_MS_MAX) || d != (double)(int)d) return -1;
        if (out) *out = (uint16_t)d;
        return 1;
    }
    if (cJSON_IsString(j)) {
        const char *s = j->valuestring;
        if (!s) return -1;
        while (*s == ' ' || *s == '\t') s++;
        const char *e = s + strlen(s);
        while (e > s && (e[-1] == ' ' || e[-1] == '\t')) e--;
        if (e == s) return 0;
        unsigned long v = 0;
        for (const char *p = s; p < e; p++) {
            if (!isdigit((unsigned char)*p)) return -1;
            v = v * 10u + (unsigned)(*p - '0');
            if (v > HUB_BT_KEY_HOLD_MS_MAX) return -1;
        }
        if (v < HUB_BT_KEY_HOLD_MS_MIN) return -1;
        if (out) *out = (uint16_t)v;
        return 1;
    }
    return -1;
}

/* A btKeepBond field (per-host SSP bonding override): 1 with *out set when present and valid
 * (boolean, 0/1, or "true"/"false"/"0"/"1"), 0 when absent, null or "" (remove, default false),
 * -1 when it cannot be used. */
static inline int hub_bt_keep_bond_json(const cJSON *j, bool *out) {
    if (!j || cJSON_IsNull(j)) return 0;
    if (cJSON_IsBool(j)) {
        if (out) *out = cJSON_IsTrue(j);
        return 1;
    }
    if (cJSON_IsNumber(j)) {
        double d = j->valuedouble;
        if (d != 0.0 && d != 1.0) return -1;
        if (out) *out = (d != 0.0);
        return 1;
    }
    if (cJSON_IsString(j)) {
        const char *s = j->valuestring;
        if (!s) return -1;
        while (*s == ' ' || *s == '\t') s++;
        const char *e = s + strlen(s);
        while (e > s && (e[-1] == ' ' || e[-1] == '\t')) e--;
        size_t n = (size_t)(e - s);
        if (n == 0) return 0;
        if ((n == 1 && s[0] == '1') || (n == 4 && strncasecmp(s, "true", 4) == 0)) {
            if (out) *out = true;
            return 1;
        }
        if ((n == 1 && s[0] == '0') || (n == 5 && strncasecmp(s, "false", 5) == 0)) {
            if (out) *out = false;
            return 1;
        }
        return -1;
    }
    return -1;
}

#endif /* HUB_BT_HOLD_FIELDS_H */
