/* Stock Logitech JSON files to Harmony-NG's own configuration, on the Hub (docs/API.md 9.4).
 *
 * The same conversion as tools/migrate_hub_configs.py, which has the reasons for each rule.
 * tests/test_stock_migrate.py runs both on the same files and compares the results: change them
 * together. */
#include "stock_migrate.h"
#include "config_sanitize.h"
#include "timezone_db.h"

#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* Logitech transport bitmask values */
#define TRANSPORT_IR         1
#define TRANSPORT_RF_DONGLE  2
#define TRANSPORT_BT_CLASSIC 8
#define TRANSPORT_BT         32
#define TRANSPORT_IP         64

#define DEFAULT_INPUT_STEP_DELAY_MS 300
#define DEVICE_INPUT_NAME_MAX       63
#define STOCK_NUMPAD_GROUP          2
#define SCREEN_BUTTONS_PER_REMOTE   240
#define SCREEN_LABEL_MAX            12 /* characters */
#define MAX_WARNINGS                200
#define STOCK_GESTURE_REMOVED       4

/* --- JSON building: a failed allocation is noted here, and the run fails at its end --- */

static int s_oom; /* one import runs at a time (the backup slot of http_api_backup.c) */

static cJSON *need(cJSON *j) {
    if (!j) s_oom = 1;
    return j;
}

static cJSON *new_obj(void) { return need(cJSON_CreateObject()); }
static cJSON *new_arr(void) { return need(cJSON_CreateArray()); }
static cJSON *clone(const cJSON *j) { return need(cJSON_Duplicate(j, 1)); }

static void put(cJSON *obj, const char *key, cJSON *val) {
    if (obj && val) cJSON_DeleteItemFromObjectCaseSensitive(obj, key);
    if (!obj || !val || !cJSON_AddItemToObject(obj, key, val)) {
        s_oom = 1;
        cJSON_Delete(val);
    }
}

static void push(cJSON *arr, cJSON *val) {
    if (!arr || !val || !cJSON_AddItemToArray(arr, val)) {
        s_oom = 1;
        cJSON_Delete(val);
    }
}

static void put_str(cJSON *obj, const char *key, const char *val) { put(obj, key, cJSON_CreateString(val)); }
static void put_num(cJSON *obj, const char *key, double val) { put(obj, key, cJSON_CreateNumber(val)); }
static void put_bool(cJSON *obj, const char *key, int val) { put(obj, key, cJSON_CreateBool(val)); }

static char *vtext(const char *fmt, va_list ap) {
    va_list ap2;
    va_copy(ap2, ap);
    int n = vsnprintf(NULL, 0, fmt, ap2);
    va_end(ap2);
    char *s = n < 0 ? NULL : malloc((size_t)n + 1);
    if (s) vsnprintf(s, (size_t)n + 1, fmt, ap);
    else s_oom = 1;
    return s;
}

__attribute__((format(printf, 2, 3)))
static void warn(cJSON *warnings, const char *fmt, ...) {
    int n = cJSON_GetArraySize(warnings);
    if (n > MAX_WARNINGS) return;
    if (n == MAX_WARNINGS) {
        push(warnings, cJSON_CreateString("more warnings are not listed"));
        return;
    }
    va_list ap;
    va_start(ap, fmt);
    char *s = vtext(fmt, ap);
    va_end(ap);
    if (s) push(warnings, cJSON_CreateString(s));
    free(s);
}

/* A growing text, for lists of names; *s is NULL until something is added */
__attribute__((format(printf, 2, 3)))
static void text_add(char **s, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    char *more = vtext(fmt, ap);
    va_end(ap);
    if (!more) return;
    size_t have = *s ? strlen(*s) : 0, add = strlen(more) + 1;
    char *grown = realloc(*s, have + add);
    if (grown) {
        memcpy(grown + have, more, add);
        *s = grown;
    } else {
        s_oom = 1;
    }
    free(more);
}

static void list_add(char **s, const char *name) { text_add(s, "%s%s", *s ? ", " : "", name); }

/* --- Reading the stock files --- */

static const cJSON *get(const cJSON *obj, const char *key) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(obj, key);
    return cJSON_IsNull(v) ? NULL : v;
}

static const char *jstr(const cJSON *obj, const char *key) {
    const char *s = cJSON_GetStringValue(get(obj, key));
    return s ? s : "";
}

static const char *jstr2(const cJSON *obj, const char *k1, const char *k2) {
    const char *s = jstr(obj, k1);
    return s[0] ? s : jstr(obj, k2);
}

static int num_int(double d, int def) {
    if (isnan(d) || isinf(d)) return def;
    return d >= INT_MAX ? INT_MAX : d <= INT_MIN ? INT_MIN : (int)d;
}

/* A number, also written as text ("500", "2.5"); def for anything else */
static int jint(const cJSON *v, int def) {
    if (cJSON_IsNumber(v)) return num_int(v->valuedouble, def);
    if (!cJSON_IsString(v) || !v->valuestring) return def;
    char *end = NULL;
    double d = strtod(v->valuestring, &end);
    if (end == v->valuestring) return def;
    while (isspace((unsigned char)*end)) end++;
    return *end ? def : num_int(d, def);
}

/* The same, where 0 also gives def */
static int jint_nz(const cJSON *obj, const char *key, int def) {
    int n = jint(get(obj, key), 0);
    return n ? n : def;
}

/* An id, number or text, under one of two keys, as text without spaces around it; "" without one */
static void jid(const cJSON *obj, const char *k1, const char *k2, char *out, size_t out_sz) {
    const char *keys[2] = { k1, k2 };
    out[0] = '\0';
    for (int i = 0; i < 2 && !out[0]; i++) {
        const cJSON *v = get(obj, keys[i]);
        if (cJSON_IsNumber(v) && v->valuedouble != 0) {
            snprintf(out, out_sz, "%.0f", v->valuedouble);
        } else if (cJSON_IsString(v)) {
            const char *p = v->valuestring;
            while (isspace((unsigned char)*p)) p++;
            size_t len = strlen(p);
            while (len && isspace((unsigned char)p[len - 1])) len--;
            if (len < out_sz) {
                memcpy(out, p, len);
                out[len] = '\0';
            }
        }
    }
}

static int contains_any(const char *hay, const char *const *words) {
    for (; *words; words++) {
        size_t n = strlen(*words);
        for (const char *p = hay; *p; p++)
            if (strncasecmp(p, *words, n) == 0) return 1;
    }
    return 0;
}

static int contains(const char *hay, const char *word) {
    const char *const words[] = { word, NULL };
    return contains_any(hay, words);
}

static int in_list(const char *s, const char *const *list) {
    for (; *list; list++)
        if (strcasecmp(s, *list) == 0) return 1;
    return 0;
}

/* The objects of a list in the order of a key, equal keys in the order of the file */
struct sorted {
    const cJSON *item;
    int key;
    int pos;
};

static int cmp_sorted(const void *a, const void *b) {
    const struct sorted *x = a, *y = b;
    if (x->key != y->key) return x->key < y->key ? -1 : 1;
    return x->pos - y->pos;
}

static struct sorted *sort_items(const cJSON *arr, int (*key)(const cJSON *item, int pos), int *n) {
    *n = 0;
    int size = cJSON_IsArray(arr) ? cJSON_GetArraySize(arr) : 0;
    if (!size) return NULL;
    struct sorted *s = calloc((size_t)size, sizeof(*s));
    if (!s) {
        s_oom = 1;
        return NULL;
    }
    int pos = 0;
    const cJSON *it;
    cJSON_ArrayForEach(it, arr) {
        if (cJSON_IsObject(it)) {
            s[*n] = (struct sorted){ it, key(it, pos), pos };
            (*n)++;
        }
        pos++;
    }
    qsort(s, (size_t)*n, sizeof(*s), cmp_sorted);
    return s;
}

/* --- Ids: a JSON object, stock id to the id on this Hub --- */

static const char *id_get(const cJSON *map, const char *stock_id) {
    return cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(map, stock_id));
}

static int id_mapped_to(const cJSON *map, const char *id) {
    const cJSON *m;
    cJSON_ArrayForEach(m, map)
        if (strcmp(m->valuestring, id) == 0) return 1;
    return 0;
}

static cJSON *find_by_id(const cJSON *arr, const char *id) {
    cJSON *it;
    cJSON_ArrayForEach(it, arr)
        if (id && strcmp(jstr(it, "id"), id) == 0) return it;
    return NULL;
}

static int is_ha(const cJSON *dev) { return strcasecmp(jstr(dev, "type"), "HomeAssistant") == 0; }

/* The Hub's own item with this name that no stock item took yet: two stock devices of one name
 * are two devices, and the same files imported again find both */
static const cJSON *match_by_name(const cJSON *hub_items, const char *name, const cJSON *taken) {
    const cJSON *it;
    cJSON_ArrayForEach(it, hub_items) {
        if (!is_ha(it) && jstr(it, "id")[0] && strcasecmp(jstr(it, "name"), name) == 0 &&
            !id_mapped_to(taken, jstr(it, "id"))) return it;
    }
    return NULL;
}

static long max_id(const cJSON *arr) {
    long max = 0;
    const cJSON *it;
    cJSON_ArrayForEach(it, arr) {
        char *end = NULL;
        const char *id = jstr(it, "id");
        long n = strtol(id, &end, 10);
        if (end != id && !*end && n > max && n < INT_MAX) max = n;
    }
    return max;
}

/* A Home Assistant device has this text as its name or id (12.2: no other device may) */
static int ha_has(const cJSON *hub_devices, const char *text) {
    const cJSON *d;
    cJSON_ArrayForEach(d, hub_devices)
        if (is_ha(d) && (strcasecmp(jstr(d, "name"), text) == 0 || strcasecmp(jstr(d, "id"), text) == 0)) return 1;
    return 0;
}

static int id_retired(const cJSON *retired, const char *id) {
    const cJSON *r;
    cJSON_ArrayForEach(r, retired) {
        char have[32];
        if (cJSON_IsNumber(r)) snprintf(have, sizeof(have), "%.0f", r->valuedouble);
        else snprintf(have, sizeof(have), "%s", cJSON_IsString(r) ? r->valuestring : "");
        if (strcmp(have, id) == 0) return 1;
    }
    return 0;
}

/* --- HID code conversion --- */

static const char *hid_key_name(unsigned usage) {
    static char single[2];
    if (usage >= 0x04 && usage <= 0x1D) {
        single[0] = (char)('a' + (usage - 0x04));
        single[1] = '\0';
        return single;
    }
    if (usage >= 0x1E && usage <= 0x26) {
        single[0] = (char)('1' + (usage - 0x1E));
        single[1] = '\0';
        return single;
    }
    switch (usage) {
        case 0x27: return "0";
        case 0x28: return "enter";
        case 0x29: return "escape";
        case 0x2A: return "backspace";
        case 0x2B: return "tab";
        case 0x2C: return "space";
        case 0x2D: return "minus";
        case 0x2E: return "equal";
        case 0x2F: return "leftbracket";
        case 0x30: return "rightbracket";
        case 0x31: return "backslash";
        case 0x33: return "semicolon";
        case 0x34: return "apostrophe";
        case 0x35: return "grave";
        case 0x36: return "comma";
        case 0x37: return "period";
        case 0x38: return "slash";
        case 0x39: return "capslock";
        case 0x3A: return "f1";  case 0x3B: return "f2";  case 0x3C: return "f3";  case 0x3D: return "f4";
        case 0x3E: return "f5";  case 0x3F: return "f6";  case 0x40: return "f7";  case 0x41: return "f8";
        case 0x42: return "f9";  case 0x43: return "f10"; case 0x44: return "f11"; case 0x45: return "f12";
        case 0x49: return "insert";
        case 0x4A: return "keyboardhome";
        case 0x4B: return "pageup";
        case 0x4C: return "delete";
        case 0x4D: return "end";
        case 0x4E: return "pagedown";
        case 0x4F: return "right";
        case 0x50: return "left";
        case 0x51: return "down";
        case 0x52: return "up";
        case 0x58: return "enter";
        default: return NULL;
    }
}

static int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int parse_hex_bytes(const char *s, size_t n, unsigned long *out) {
    unsigned long v = 0;
    for (size_t i = 0; i < n; i++) {
        int h = hex_val(s[i]);
        if (h < 0) return -1;
        v = (v << 4) | (unsigned long)h;
    }
    *out = v;
    return 0;
}

static void convert_hid_code(const char *code, char *out, size_t out_sz, char *lost, size_t lost_sz) {
    if (lost && lost_sz) lost[0] = '\0';
    if (!out || out_sz == 0) return;
    out[0] = '\0';
    if (!code) return;

    const char *p = code;
    while (*p && isspace((unsigned char)*p)) p++;
    if (!*p) return;

    if (strncmp(p, "HID:", 4) == 0) {
        snprintf(out, out_sz, "%s", p);
        return;
    }

    /* "0xPP, 0xUUUU" anywhere in it */
    for (const char *ox = strstr(p, "0x"); ox; ox = strstr(ox + 1, "0x")) {
        unsigned long pg = 0, us = 0;
        if (parse_hex_bytes(ox + 2, 2, &pg) != 0) continue;
        const char *cm = ox + 4;
        while (isspace((unsigned char)*cm)) cm++;
        if (*cm++ != ',') continue;
        while (isspace((unsigned char)*cm)) cm++;
        if (strncmp(cm, "0x", 2) != 0 || parse_hex_bytes(cm + 2, 4, &us) != 0) continue;
        snprintf(out, out_sz, "HID:%02lX:%04lX", pg, us);
        return;
    }

    if (strncasecmp(p, "G:HID", 5) != 0) {
        snprintf(out, out_sz, "%s", p);
        return;
    }

    int has_key = 0;
    unsigned kpage = 0, kusage = 0;
    unsigned mods = 0, guessed = 0;
    int unread = 0;

    const char *s = p;
    while ((s = strchr(s, '(')) != NULL) {
        s++;
        const char *e = strchr(s, ')');
        if (!e) break;
        char digits[128];
        size_t dlen = 0;
        int bad = 0;
        for (const char *q = s; q < e; q++) {
            if (isspace((unsigned char)*q) || *q == ',') continue;
            if (hex_val(*q) < 0) { bad = 1; break; }
            if (dlen + 1 < sizeof(digits)) digits[dlen++] = *q;
            else { bad = 1; break; }
        }
        digits[dlen] = '\0';
        s = e + 1;
        if (dlen == 0) continue;
        if (bad) { unread = 1; continue; }
        if (dlen <= 2) {
            unsigned long mv = 0;
            parse_hex_bytes(digits, dlen, &mv);
            mods |= (unsigned)mv;
            guessed |= (unsigned)mv;
            continue;
        }
        size_t step = (dlen % 8 == 0) ? 8 : ((dlen % 6 == 0) ? 6 : 0);
        if (!step) { unread = 1; continue; }
        for (size_t i = 0; i < dlen; i += step) {
            unsigned long pg = 0, mv = 0, us = 0;
            parse_hex_bytes(digits + i, 2, &pg);
            if (step == 8) {
                parse_hex_bytes(digits + i + 2, 2, &mv);
                parse_hex_bytes(digits + i + 4, 4, &us);
                mods |= (unsigned)mv;
            } else {
                parse_hex_bytes(digits + i + 2, 4, &us);
            }
            if (us == 0) continue;
            if (pg == 0x07 && us >= 0xE0 && us <= 0xE7) {
                mods |= 1U << (us - 0xE0);
            } else if (!has_key) {
                has_key = 1;
                kpage = (unsigned)pg;
                kusage = (unsigned)us;
            } else {
                unread = 1;
            }
        }
    }

    if (!has_key) {
        if (mods && !(mods & (mods - 1)) && !unread) {
            unsigned bit = 0;
            unsigned tmp = mods;
            while (tmp > 1) { tmp >>= 1; bit++; }
            snprintf(out, out_sz, "HID:07:%04X", 0xE0U + bit);
            return;
        }
        snprintf(out, out_sz, "%s", p);
        if (mods && lost && lost_sz) snprintf(lost, lost_sz, "its modifier (no key found)");
        return;
    }

    if (!mods) {
        snprintf(out, out_sz, "HID:%02X:%04X", kpage, kusage);
        if (unread && lost && lost_sz) snprintf(lost, lost_sz, "part of the code it could not read");
        return;
    }

    static const struct { const char *name; unsigned mask; } mod_tbl[] = {
        { "ctrl",  0x11 },
        { "shift", 0x22 },
        { "alt",   0x44 },
        { "win",   0x88 },
    };
    char pref[64];
    pref[0] = '\0';
    size_t plen = 0;
    for (size_t i = 0; i < 4; i++) {
        if (mods & mod_tbl[i].mask) {
            int w = snprintf(pref + plen, sizeof(pref) - plen, "%s+", mod_tbl[i].name);
            if (w > 0 && plen + (size_t)w < sizeof(pref)) plen += (size_t)w;
        }
    }
    const char *kname = (kpage == 0x07) ? hid_key_name(kusage) : NULL;
    if (!kname) {
        snprintf(out, out_sz, "HID:%02X:%04X", kpage, kusage);
        if (lost && lost_sz) snprintf(lost, lost_sz, "its modifier %.*s (the key has no name to carry it)", (int)plen - 1, pref);
        return;
    }
    snprintf(out, out_sz, "%s%s", pref, kname);
    if (unread && lost && lost_sz) snprintf(lost, lost_sz, "part of the code it could not read");
    else if (guessed && lost && lost_sz) snprintf(lost, lost_sz, "modifier %.*s read from a short bracket of the stock code, check it",
                                                     (int)plen - 1, pref);
}

/* --- Commands and transports --- */

static const char *stock_ip_plugin(const char *mfg, const char *mdl) {
    return contains(mfg, "roku") || contains(mdl, "roku") ? "roku-ecp" : NULL;
}

/* The transport of a stock TransportType (IR first, then Bluetooth, then a plugin), or NULL */
static const char *stock_transport(int bits, const char *plugin_id) {
    if (bits & TRANSPORT_IR) return "ir";
    if (bits & TRANSPORT_BT) return "bt";
    if ((bits & TRANSPORT_IP) && plugin_id) return "plugin";
    return NULL;
}

static void transport_label(int bits, char *out, size_t out_sz) {
    const char *l = bits & TRANSPORT_IR ? "IR" : bits & TRANSPORT_BT ? "Bluetooth" : bits & TRANSPORT_IP ? "network"
                    : bits & TRANSPORT_BT_CLASSIC ? "classic Bluetooth" : bits & TRANSPORT_RF_DONGLE ? "RF dongle" : NULL;
    if (l) snprintf(out, out_sz, "%s", l);
    else snprintf(out, out_sz, "transport %d", bits);
}

static const char *dropped_reason(int bits, const char *plugin_id) {
    if ((bits & TRANSPORT_IP) && !plugin_id) return "no Harmony-NG plugin for this device";
    if (bits & (TRANSPORT_IR | TRANSPORT_BT | TRANSPORT_IP)) return "transport not migrated for this device";
    return "transport not supported";
}

/* The stored name of the device's command of this name (case ignored), or NULL */
static const char *command_named(const cJSON *commands, const char *name) {
    const cJSON *c;
    cJSON_ArrayForEach(c, commands) {
        const char *n = jstr(c, "name");
        if (n[0] && strcasecmp(n, name) == 0) return n;
    }
    return NULL;
}

static const cJSON *stock_feature(const cJSON *item, const char *ftype) {
    const cJSON *f;
    cJSON_ArrayForEach(f, get(item, "DeviceFeatures"))
        if (strcmp(jstr(f, "__type"), ftype) == 0) return f;
    return NULL;
}

/* --- Steps of a device: its power and its inputs --- */

static int key_order(const cJSON *item, int pos) {
    (void)pos;
    return jint(get(item, "Order"), 0);
}

static int step_ms(long ms) { return ms < 0 ? 0 : ms > STEP_DELAY_MAX_MS ? STEP_DELAY_MAX_MS : (int)ms; }

static cJSON *stock_action_steps(const cJSON *actions, int input_delays) {
    cJSON *out = new_arr();
    int n = 0, count = 0;
    struct sorted *s = sort_items(actions, key_order, &n);
    cJSON *last = NULL;
    for (int i = 0; i < n; i++) {
        const cJSON *a = s[i].item;
        if (input_delays && strcmp(jstr(a, "__type"), "IRDelayAction") == 0) {
            /* the wait is stored on the command before it */
            if (last) put_num(last, "delay", step_ms((long)jint(get(last, "delay"), 0) + step_ms(jint(get(a, "Delay"), 0))));
            continue;
        }
        const char *cmd = jstr2(a, "IRCommandName", "CommandName");
        if (!cmd[0]) continue;
        const cJSON *dur = get(a, "Duration");
        last = new_obj();
        put_str(last, "type", "Command");
        put_str(last, "command", cmd);
        put_num(last, "delay", cJSON_IsNumber(dur) ? step_ms(jint(dur, 0)) : 0);
        put_num(last, "order", count++);
        push(out, last);
        if (s_oom) break; /* last may be gone */
    }
    free(s);
    return out;
}

static int input_navigation(const char *name) {
    static const char *const nav[] = { "directionup", "directiondown", "directionleft", "directionright", "select",
                                       "ok", "enter", "back", "return", "exit", "menu", NULL };
    return in_list(name, nav);
}

/* A command that selects an input by itself, not a key that opens or steps through a menu */
static int direct_input_command(const char *name) {
    static const char *const menu[] = { "inputselect", "inputnext", "inputprev", "inputprevious", "inputtoggle",
                                        "inputcycle", "inputmenu", NULL };
    return strncasecmp(name, "input", 5) == 0 && name[5] && !in_list(name, menu);
}

/* A navigation key comes before any command that selects an input by itself: what the sequence
 * selects depends on the input the device is on. The Exit presses that open it do not count. */
static int input_is_walk(const cJSON *steps) {
    int anchored = 0, opening = 1;
    const cJSON *st;
    cJSON_ArrayForEach(st, steps) {
        const char *n = jstr(st, "command");
        if (opening && strcasecmp(n, "exit") == 0) continue;
        opening = 0;
        if (direct_input_command(n)) anchored = 1;
        else if (input_navigation(n) && !anchored) return 1;
    }
    return 0;
}

/* 1 to 63 bytes without control characters, as a save takes it (config_sanitize.c) */
static int input_name_ok(const char *name) {
    size_t len = strlen(name);
    if (!len || len > DEVICE_INPUT_NAME_MAX) return 0;
    for (const unsigned char *p = (const unsigned char *)name; *p; p++)
        if (*p < 0x20 || *p == 0x7F || (*p == 0xC2 && p[1] < 0xA0)) return 0;
    return 1;
}

static int next_command_id(const cJSON *commands) {
    int max = -1;
    const cJSON *c;
    cJSON_ArrayForEach(c, commands) {
        int id = jint(get(c, "id"), -1);
        if (id > max && id < INT_MAX) max = id;
    }
    return max < 0 ? cJSON_GetArraySize(commands) : max + 1;
}

/* One stock input that can become an entry of the device's list */
struct input_cand {
    char *name;
    const char *stored; /* its command, NULL for a macro */
    char *names;        /* the stock commands, for a warning */
    char *key;          /* what it sends: inputs with the same cannot be told apart */
    cJSON *macro;
    int several;        /* stock sends more than one command */
};

/* An input's name without spaces around it; one too long for out is cut before a letter */
static void trimmed_name(const char *s, char *out, size_t out_sz) {
    while (isspace((unsigned char)*s)) s++;
    size_t len = strlen(s);
    if (len >= out_sz)
        for (len = out_sz - 1; len && ((unsigned char)s[len] & 0xC0) == 0x80; ) len--;
    while (len && isspace((unsigned char)s[len - 1])) len--;
    memcpy(out, s, len);
    out[len] = '\0';
}

static cJSON *input_macro_steps(const cJSON *steps, const cJSON *cmds, int gap) {
    cJSON *out = new_arr();
    const cJSON *st;
    cJSON_ArrayForEach(st, steps) {
        const char *stored = command_named(cmds, jstr(st, "command"));
        cJSON *c = new_obj();
        put_str(c, "type", "command");
        put_str(c, "command", stored ? stored : "");
        push(out, c);
        if (!st->next) break;
        int wait = jint(get(st, "delay"), 0);
        cJSON *d = new_obj();
        put_str(d, "type", "delay");
        put_num(d, "delay", wait > gap ? wait : gap);
        push(out, d);
    }
    return out;
}

/* The device's input list, and the macros it needs added to cmds (the rules are described at
 * stock_device_inputs() of the Python tool). NULL without one. */
static cJSON *stock_device_inputs(const cJSON *item, cJSON *cmds, const char *dev, cJSON *warnings) {
    const cJSON *feat = stock_feature(item, "InputFeature");
    const cJSON *raw = get(feat, "Inputs"), *inp;
    int n_raw = cJSON_IsArray(raw) ? cJSON_GetArraySize(raw) : 0;
    if (!n_raw) return NULL;
    if (jint(get(feat, "InputType"), 0) == 4) {
        warn(warnings, "device '%s': %d inputs not migrated as its input list (stock InputType 4 cycles through one key)",
             dev, n_raw);
        return NULL;
    }
    int gap = step_ms(jint(get(feat, "InputDelay"), 0));
    if (gap <= 0) gap = DEFAULT_INPUT_STEP_DELAY_MS;
    struct input_cand *cands = calloc((size_t)n_raw, sizeof(*cands));
    if (!cands) {
        s_oom = 1;
        return NULL;
    }
    int n = 0;
    cJSON_ArrayForEach(inp, raw) {
        char name[256];
        trimmed_name(jstr(inp, "InputName"), name, sizeof(name));
        if (!name[0]) continue;
        cJSON *steps = stock_action_steps(get(inp, "Actions"), 1);
        int size = cJSON_GetArraySize(steps);
        const cJSON *st;
        const char *last = size ? jstr(cJSON_GetArrayItem(steps, size - 1), "command") : "";
        struct input_cand c = { 0 };
        int one = 1, closers_only = 1;
        const char *missing = NULL;
        cJSON_ArrayForEach(st, steps) {
            const char *cmd = jstr(st, "command");
            list_add(&c.names, cmd);
            text_add(&c.key, "%s\n", cmd);
            if (strcasecmp(cmd, last) != 0) {
                one = 0;
                if (strcasecmp(cmd, "exit") != 0) closers_only = 0;
            }
            if (!missing && !command_named(cmds, cmd)) missing = cmd;
        }
        const struct input_cand *before = NULL;
        for (int i = 0; i < n && !before; i++)
            if (strcasecmp(cands[i].name, name) == 0) before = &cands[i];
        const char *stored = command_named(cmds, last);
        int keep = 0;
        if (before) {
            int same = size && ((c.key && before->key && strcasecmp(before->key, c.key) == 0) ||
                                (before->stored && strcasecmp(before->stored, last) == 0));
            if (!same) warn(warnings, "device '%s': input '%s' listed twice, the second left out", dev, name);
        } else if (!input_name_ok(name)) {
            warn(warnings, "device '%s': input '%s' left out (a name is 1 to 63 bytes without control characters)", dev, name);
        } else if (!size) {
            warn(warnings, "device '%s': input '%s' not in its input list (no command)", dev, name);
        } else if (closers_only && !input_navigation(last)) {
            if (stored) {
                c.stored = stored;
                c.several = !one;
                free(c.key);
                c.key = NULL;
                text_add(&c.key, "%s", stored);
                keep = 1;
            } else {
                warn(warnings, "device '%s': input '%s' not in its input list (command '%s' not migrated)", dev, name, last);
            }
        } else if (one || input_is_walk(steps)) {
            warn(warnings, "device '%s': input '%s' not in its input list (stock sends %s: not one command that selects it)",
                 dev, name, c.names);
        } else if (missing) {
            warn(warnings, "device '%s': input '%s' not in its input list (command '%s' not migrated)", dev, name, missing);
        } else if (2 * size - 1 > MACRO_STEPS_MAX) {
            warn(warnings, "device '%s': input '%s' not in its input list (stock sends %d commands, more than a macro of "
                 "%d steps holds)", dev, name, size, MACRO_STEPS_MAX);
        } else {
            c.macro = input_macro_steps(steps, cmds, gap);
            c.several = 1;
            keep = 1;
        }
        if (keep) c.name = strdup(name);
        if (keep && c.name && c.key && c.names) {
            cands[n++] = c;
        } else {
            if (keep) s_oom = 1;
            free(c.name);
            free(c.names);
            free(c.key);
            cJSON_Delete(c.macro);
        }
        cJSON_Delete(steps);
    }

    cJSON *out = new_arr();
    for (int i = 0; i < n; i++) {
        struct input_cand *c = &cands[i];
        char *group = NULL;
        int sharing = 0, first = 1;
        for (int k = 0; k < n; k++) {
            if (strcasecmp(cands[k].key, c->key) != 0) continue;
            sharing++;
            if (k < i) first = 0;
            text_add(&group, "%s'%s'", group ? ", " : "", cands[k].name);
        }
        if (sharing > 1) {
            /* one command cannot select each of them: all are left out */
            if (first)
                warn(warnings, "device '%s': inputs %s not in its input list (all send %s: one command cannot select each "
                     "of them)", dev, group ? group : "", c->stored ? c->stored : c->names);
        } else if (cJSON_GetArraySize(out) >= DEVICE_INPUTS_MAX) {
            warn(warnings, "device '%s': input '%s' left out (at most %d inputs)", dev, c->name, DEVICE_INPUTS_MAX);
        } else {
            char macro[sizeof("Input  4294967295") + DEVICE_INPUT_NAME_MAX];
            const char *cmd = c->stored;
            if (c->macro) {
                snprintf(macro, sizeof(macro), "Input %s", c->name);
                for (unsigned k = 2; command_named(cmds, macro); k++) snprintf(macro, sizeof(macro), "Input %s %u", c->name, k);
                cJSON *m = new_obj();
                put_str(m, "name", macro);
                put_num(m, "id", next_command_id(cmds));
                put_str(m, "keyCode", "");
                put_str(m, "raw", "");
                put_str(m, "transport", "macro");
                put(m, "macroSteps", c->macro);
                c->macro = NULL;
                push(cmds, m);
                cmd = macro;
                warn(warnings, "device '%s': input '%s' is the new command '%s', a macro of what stock sends (%s)", dev,
                     c->name, macro, c->names);
            } else if (c->several) {
                warn(warnings, "device '%s': input '%s' takes its last command, %s (stock sends %s; the commands before it "
                     "are not kept)", dev, c->name, cmd, c->names);
            }
            cJSON *e = new_obj();
            put_str(e, "name", c->name);
            put_str(e, "command", cmd);
            push(out, e);
        }
        free(group);
    }
    for (int i = 0; i < n; i++) {
        free(cands[i].name);
        free(cands[i].names);
        free(cands[i].key);
        cJSON_Delete(cands[i].macro);
    }
    free(cands);
    if (cJSON_GetArraySize(out) == 0) {
        cJSON_Delete(out);
        return NULL;
    }
    return out;
}

/* --- Devices --- */

/* A command's code, converted; lost gets what to check in it */
static void put_code(cJSON *cmd, const char *key, const char *code, char *lost, size_t lost_sz) {
    char hid[128];
    lost[0] = '\0';
    while (isspace((unsigned char)*code)) code++;
    if (strncasecmp(code, "G:HID", 5) == 0 || strstr(code, "0x")) {
        /* only a HID code is rewritten; a long infrared code is kept as it is */
        convert_hid_code(code, hid, sizeof(hid), lost, lost_sz);
        if (strncmp(hid, code, strlen(hid)) != 0) {
            put_str(cmd, key, hid);
            return;
        }
    }
    put_str(cmd, key, code);
    cJSON *v = cJSON_GetObjectItemCaseSensitive(cmd, key);
    char *s = cJSON_GetStringValue(v);
    size_t len = s ? strlen(s) : 0;
    while (len && isspace((unsigned char)s[len - 1])) s[--len] = '\0';
}

/* The TransportType a command goes by, 0 when it has none and follows the device */
static int command_transport(const cJSON *cmd) {
    const cJSON *t = get(cmd, "TransportType");
    return cJSON_IsNumber(t) ? jint(t, 0) : 0;
}

static cJSON *convert_device(const cJSON *item, const char *id, const char *name, stock_migrate_result_t *out) {
    const cJSON *d = get(item, "Device"), *stock_cmds = get(item, "Commands"), *c;
    cJSON *warnings = out->warnings;
    if (!cJSON_IsArray(stock_cmds)) stock_cmds = NULL;
    const char *disp_type = jstr2(d, "DeviceTypeDisplayName", "Type");
    const char *plugin_id = stock_ip_plugin(jstr(d, "Manufacturer"), jstr(d, "Model"));
    const char *model = jstr(d, "Model");
    int transport = jint_nz(d, "Transport", TRANSPORT_IR);
    int is_mqtt = contains(disp_type, "mqtt");
    const char *default_tr = stock_transport(transport, plugin_id);

    /* Each command goes over the transport of its own TransportType, or the device's. More than
     * one transport makes a Combined device, with IR first. */
    static const char *const order[] = { "ir", "bt", "plugin" };
    int has[3] = { 0, 0, 0 };
    if (!is_mqtt) {
        cJSON_ArrayForEach(c, stock_cmds) {
            int ctt = command_transport(c);
            const char *tr = ctt ? stock_transport(ctt, plugin_id) : default_tr;
            for (int i = 0; i < 3; i++)
                if (jstr(c, "Name")[0] && tr && strcmp(tr, order[i]) == 0) has[i] = 1;
        }
        if (!has[0] && !has[1] && !has[2]) {
            if (!default_tr) {
                int bt = contains(disp_type, "bluetooth");
                default_tr = bt ? "bt" : "ir";
                warn(warnings, "device '%s': unsupported stock transport %d, migrated as %s", name, transport, bt ? "BT" : "IR");
            }
            for (int i = 0; i < 3; i++) has[i] = strcmp(default_tr, order[i]) == 0;
        }
    }
    int combined = has[0] + has[1] + has[2] > 1;
    int is_bt = has[1] && !combined;
    char type[64];
    if (has[2] && !combined) snprintf(type, sizeof(type), "plugin:%s", plugin_id);
    else snprintf(type, sizeof(type), "%s", is_mqtt ? "MQTT" : combined ? "Combined" : is_bt ? "BT" : "IR");

    /* a stock IR device on port 0 was sent by the handheld remote only: its "RF remote" output */
    int port = jint(get(d, "ControlPort"), 7);
    if (strcmp(type, "IR") == 0 && port == 0) port = 0x80;

    cJSON *cmds = new_arr();
    int idx = -1, plugin_cmds = 0, lost_count = 0, skipped_ctt[8], skipped_n[8] = { 0 }, n_skipped = 0;
    char *skipped[8] = { NULL }, *lost_list = NULL;
    cJSON_ArrayForEach(c, stock_cmds) {
        idx++;
        const char *cname = jstr(c, "Name");
        if (!cname[0]) continue;
        int ctt = command_transport(c);
        const char *tr = is_mqtt ? "mqtt" : ctt ? stock_transport(ctt, plugin_id) : default_tr;
        if (!tr) {
            if (!ctt) ctt = transport;
            int k = 0;
            while (k < n_skipped && skipped_ctt[k] != ctt) k++;
            if (k == 8) k = 7; /* more kinds than stock has: counted with the last one */
            if (k == n_skipped) skipped_ctt[n_skipped++] = ctt;
            list_add(&skipped[k], cname);
            skipped_n[k]++;
            out->dropped_commands++;
            continue;
        }
        cJSON *co = new_obj();
        put_str(co, "name", cname);
        const cJSON *cid = get(c, "Id");
        if (!cid || (cJSON_IsNumber(cid) && cid->valuedouble == 0) || (cJSON_IsString(cid) && !cid->valuestring[0]))
            cid = get(c, "Id-");
        if (!cid || (cJSON_IsNumber(cid) && cid->valuedouble == 0) || (cJSON_IsString(cid) && !cid->valuestring[0]))
            put_num(co, "id", idx);
        else
            put(co, "id", clone(cid));
        if (strcmp(tr, "plugin") == 0) {
            char *code = NULL;
            text_add(&code, "PLUGIN:%s:%s", plugin_id, cname);
            put_str(co, "keyCode", code ? code : "");
            put_str(co, "raw", code ? code : "");
            free(code);
            plugin_cmds++;
        } else {
            char lost[128], lost_raw[128];
            put_code(co, "keyCode", jstr(c, "KeyCode"), lost, sizeof(lost));
            put_code(co, "raw", jstr(c, "Raw"), lost_raw, sizeof(lost_raw));
            if (lost[0] || lost_raw[0]) {
                text_add(&lost_list, "%s%s (%s)", lost_list ? ", " : "", cname, lost[0] ? lost : lost_raw);
                lost_count++;
            }
        }
        if (combined) {
            put_str(co, "transport", tr);
            if (strcmp(tr, "plugin") == 0) put_str(co, "plugin", plugin_id);
        }
        if (strcmp(tr, "ir") == 0) put_num(co, "port", port);
        push(cmds, co);
    }
    if (is_bt) {
        static const char *const own[2][2] = { { "Connect", "CONNECT" }, { "Disconnect", "DISCONNECT" } };
        for (int i = 0; i < 2; i++) {
            if (command_named(cmds, own[i][0])) continue;
            cJSON *co = new_obj();
            put_str(co, "name", own[i][0]);
            put_num(co, "id", 9001 + i);
            put_str(co, "keyCode", own[i][1]);
            put_str(co, "raw", own[i][1]);
            push(cmds, co);
        }
    }

    for (int done = 0; done < n_skipped; done++) {
        int k = -1; /* in the order of the stock value */
        for (int i = 0; i < n_skipped; i++)
            if (skipped_n[i] && (k < 0 || skipped_ctt[i] < skipped_ctt[k])) k = i;
        if (k < 0) break;
        char label[32];
        transport_label(skipped_ctt[k], label, sizeof(label));
        warn(warnings, "device '%s': %d %s commands not migrated (%s): %s", name, skipped_n[k], label,
             dropped_reason(skipped_ctt[k], plugin_id), skipped[k] ? skipped[k] : "");
        skipped_n[k] = 0;
        free(skipped[k]);
    }
    if (combined)
        warn(warnings, "device '%s': stock transport %d, migrated as a Combined device (%s%s%s)", name, transport,
             has[0] ? "ir" : "bt", has[0] && has[1] ? ", bt" : "", has[2] ? ", plugin" : "");
    if (plugin_cmds)
        warn(warnings, "device '%s': %d network commands migrated for the %s plugin: install it and set the device's address "
             "in its plugin settings", name, plugin_cmds, plugin_id);
    if (lost_list)
        warn(warnings, "device '%s': %d commands to check, their stock code was not fully kept or partly guessed: %s", name,
             lost_count, lost_list);
    free(lost_list);

    const cJSON *power = stock_feature(item, "PowerFeature");
    cJSON *p_on = stock_action_steps(get(power, "PowerOnActions"), 0);
    cJSON *p_off = stock_action_steps(get(power, "PowerOffActions"), 0);
    cJSON *toggle = stock_action_steps(get(power, "PowerToggleActions"), 0);
    int explicit_power = cJSON_GetArraySize(p_on) || cJSON_GetArraySize(p_off);
    int ptype = jint(get(power, "PowerTypeId"), -1);
    int manual = (ptype == 0 || ptype == 3) && !(strcmp(model, "PlayStation 4") == 0 && explicit_power);
    const cJSON *always = get(power, "IsPowerAlwaysOn");
    const char *tcmd = jstr(cJSON_GetArrayItem(toggle, 0), "command");
    if (tcmd[0] && !explicit_power && strcasecmp(tcmd, "powertoggle") != 0 && strcasecmp(tcmd, "power") != 0) {
        /* another toggle has no fallback of the Hub: it is both sequences */
        cJSON_Delete(p_on);
        cJSON_Delete(p_off);
        p_on = clone(toggle);
        p_off = clone(toggle);
    }
    cJSON_Delete(toggle);

    cJSON *dev = new_obj();
    put_str(dev, "id", id);
    put_str(dev, "name", name);
    put_str(dev, "manufacturer", jstr(d, "Manufacturer"));
    put_str(dev, "model", model);
    put_str(dev, "type", type);
    put_num(dev, "controlPort", port);
    put_str(dev, "icon", "");
    put_num(dev, "interDeviceDelay", jint_nz(d, "InterDeviceDelay", 500));
    put_num(dev, "interKeyDelay", jint_nz(d, "InterKeyDelay", 100));
    put_num(dev, "holdInterKeyDelay", jint_nz(d, "HoldInterKeyDelay", 200));
    put_num(dev, "defaultInterDeviceDelay", jint_nz(d, "DefaultInterDeviceDelay", 500));
    put_num(dev, "powerOnDelay", jint_nz(power, "PowerOnDelay", jint_nz(d, "PowerOnDelay", 1500)));
    put_bool(dev, "isPowerAlwaysOn", manual || cJSON_IsTrue(always) || (cJSON_IsNumber(always) && always->valuedouble != 0));
    put_str(dev, "bdaddr", jstr(d, "BTAddress"));
    put_str(dev, "btHost", jstr(d, "BTAddress"));
    put_num(dev, "btReconnectDurationSec", 0);
    put_num(dev, "btReconnectDelaySec", -1);
    put_str(dev, "btTriggerDeviceId", "");
    put_str(dev, "btTriggerCommandName", "");
    put(dev, "powerOnSequence", p_on);
    put(dev, "powerOffSequence", p_off);
    if (combined) {
        cJSON *trs = new_arr();
        for (int i = 0; i < 3; i++)
            if (has[i]) push(trs, cJSON_CreateString(order[i]));
        put(dev, "transports", trs);
    }
    if (has[2]) {
        put_str(dev, "plugin", plugin_id);
        put(dev, "config", cJSON_CreateObject());
    }
    const cJSON *pmr = get(d, "PressMinRepeats");
    if (cJSON_IsNumber(pmr) && pmr->valuedouble >= 0 && (has[0] || is_mqtt))
        put_num(dev, "pressMinRepeats", pmr->valuedouble > PRESS_MIN_REPEATS_MAX ? PRESS_MIN_REPEATS_MAX : pmr->valueint);
    if (is_mqtt) {
        put_bool(dev, "mqttEnabled", 1);
        put_str(dev, "mqttTopic", "{base_topic}/button/{device}/{command}");
        put_num(dev, "mqttPulseMs", 1000);
    }
    cJSON *inputs = stock_device_inputs(item, cmds, name, warnings);
    if (inputs) put(dev, "inputs", inputs);
    put(dev, "commands", cmds);
    return dev;
}

/* --- Activities --- */

static const char *activity_icon(const char *name, const char *type) {
    static const struct { const char *words[4]; const char *icon; } icons[] = {
        { { "shield", "nvidia" }, "shield.png" },
        { { "ps5", "playstation", "ps4", "ps3" }, "playstation.png" },
        { { "switch", "nintendo", "wii" }, "switch.png" },
        { { "xbox", "one", "series" }, "xbox.png" },
        { { "apple", "atv" }, "appletv.png" },
        { { "kodi", "media", "stream" }, "kodi.png" },
        { { "tv", "television" }, "watch_tv.png" },
        { { "movie", "cinema", "film" }, "watch_movie.png" },
        { { "music", "listen", "audio", "stereo" }, "listen_music.png" },
        { { "power", "off" }, "power_off.png" },
    };
    for (size_t i = 0; i < sizeof(icons) / sizeof(icons[0]); i++)
        for (int w = 0; w < 4 && icons[i].words[w]; w++)
            if (contains(name, icons[i].words[w]) || contains(type, icons[i].words[w])) return icons[i].icon;
    return "generic.png";
}

static int key_role(const cJSON *r, int pos) {
    (void)pos;
    return jint_nz(r, "PowerOnOrder", jint_nz(r, "order", 999));
}

static int key_action(const cJSON *a, int pos) {
    const cJSON *o = get(a, "ActionOrder");
    return jint(o ? o : get(a, "Order"), pos);
}

static int key_none(const cJSON *a, int pos) {
    (void)a;
    return pos;
}

/* The device of a role or step: its id on this Hub, NULL when the import has no such device
 * (its stock id could be another device's id here) */
static const char *mapped_device(const cJSON *obj, const cJSON *dev_map, char *raw, size_t raw_sz) {
    jid(obj, "DeviceId-", "DeviceId", raw, raw_sz);
    if (!raw[0]) jid(obj, "deviceId", "deviceId", raw, raw_sz);
    return raw[0] ? id_get(dev_map, raw) : NULL;
}

static const cJSON *stock_item(const cJSON *stock_devices, const char *raw_id) {
    const cJSON *it;
    cJSON_ArrayForEach(it, stock_devices) {
        char id[48];
        jid(get(it, "Device"), "Id-", "Id", id, sizeof(id));
        if (id[0] && strcmp(id, raw_id) == 0) return it;
    }
    return NULL;
}

/* The macro command of the device's input of this name, or NULL */
static const char *input_macro(const cJSON *dev, const char *input) {
    const cJSON *e, *c;
    cJSON_ArrayForEach(e, get(dev, "inputs")) {
        if (strcasecmp(jstr(e, "name"), input) != 0) continue;
        cJSON_ArrayForEach(c, get(dev, "commands"))
            if (strcmp(jstr(c, "name"), jstr(e, "command")) == 0 && strcmp(jstr(c, "transport"), "macro") == 0)
                return jstr(c, "name");
    }
    return NULL;
}

static void add_input_step(cJSON *seq, const char *dev_id, const char *command, int delay) {
    int n = cJSON_GetArraySize(seq);
    cJSON *st = new_obj();
    put_num(st, "id", 9000 + n);
    put_str(st, "type", "Command");
    put_str(st, "deviceId", dev_id);
    put_str(st, "command", command);
    put_num(st, "delay", delay);
    put_num(st, "order", n);
    push(seq, st);
}

/* The steps that select each role's input, one input per device, in the order of power on */
static void add_input_steps(cJSON *seq, const cJSON *a, const cJSON *stock_devices, const cJSON *devs,
                            const cJSON *dev_map, cJSON *warnings) {
    int n = 0;
    struct sorted *roles = sort_items(get(a, "Roles"), key_role, &n);
    cJSON *done = new_obj();
    for (int i = 0; i < n; i++) {
        char raw[48], input[256];
        const char *id = mapped_device(roles[i].item, dev_map, raw, sizeof(raw));
        trimmed_name(jstr(get(roles[i].item, "SelectedInput"), "Name"), input, sizeof(input));
        if (!id || !input[0] || cJSON_HasObjectItem(done, raw)) continue;
        put_bool(done, raw, 1);
        const cJSON *item = stock_item(stock_devices, raw), *feat = stock_feature(item, "InputFeature"), *inp;
        if (!feat) continue;
        const cJSON *actions = NULL;
        cJSON_ArrayForEach(inp, get(feat, "Inputs")) {
            char name[256];
            trimmed_name(jstr(inp, "InputName"), name, sizeof(name));
            if (strcasecmp(name, input) != 0) continue;
            actions = get(inp, "Actions");
            break;
        }
        cJSON *steps = stock_action_steps(actions, 1);
        int size = cJSON_GetArraySize(steps);
        int gap = step_ms(jint(get(feat, "InputDelay"), 0));
        if (gap <= 0) gap = DEFAULT_INPUT_STEP_DELAY_MS;
        const char *macro = input_macro(find_by_id(devs, id), input);
        if (!size) {
            const cJSON *t = get(feat, "InputType");
            char type[16] = "None";
            if (t) snprintf(type, sizeof(type), "%d", jint(t, 0));
            const char *dname = jstr(get(item, "Device"), "Name");
            warn(warnings, "activity '%s': input '%s' on '%s' not migrated (no direct input commands, stock InputType %s)",
                 jstr(a, "Name"), input, dname[0] ? dname : raw, type);
        } else if (macro) {
            int last = jint(get(cJSON_GetArrayItem(steps, size - 1), "delay"), 0);
            add_input_step(seq, id, macro, last > gap ? last : gap);
        } else {
            const cJSON *st;
            cJSON_ArrayForEach(st, steps) {
                int delay = jint(get(st, "delay"), 0);
                add_input_step(seq, id, jstr(st, "command"), delay > gap ? delay : gap);
            }
        }
        cJSON_Delete(steps);
    }
    cJSON_Delete(done);
    free(roles);
}

/* A step's wait in ms. Only the Duration of a stock delay is in seconds. */
static int action_delay(const cJSON *s, int stock_action) {
    static const char *const keys[] = { "delay", "delay_ms", "delayMs", "Delay", NULL };
    int is_delay = stock_action && strcmp(jstr(s, "__type"), "DelayActivityAction") == 0;
    for (int i = 0; keys[i]; i++) {
        const cJSON *v = get(s, keys[i]);
        if (!v) continue;
        int ms = step_ms(jint(v, 0));
        if (ms || i == 0 || is_delay) return ms;
    }
    const cJSON *dur = get(s, "Duration");
    if (!is_delay) return step_ms(jint(dur, 0));
    double sec = cJSON_IsNumber(dur) ? dur->valuedouble : 0;
    if (cJSON_IsString(dur)) {
        char *end = NULL;
        sec = strtod(dur->valuestring, &end);
        if (*end) sec = 0;
    }
    return step_ms(num_int(sec * 1000 + 0.5, 0));
}

/* An activity's own steps, after what seq already holds. A sequence in Harmony-NG's form is taken
 * in its order, stock actions in the order stock runs them. */
static void add_activity_steps(cJSON *seq, const cJSON *a, const char *own, const char *own2, const char *stock_key,
                               const cJSON *dev_map, cJSON *warnings) {
    const cJSON *list = get(a, own);
    if (!cJSON_GetArraySize(list)) list = get(a, own2);
    int stock_action = !cJSON_GetArraySize(list);
    if (stock_action) list = get(a, stock_key);
    int n = 0;
    struct sorted *s = sort_items(list, stock_action ? key_action : key_none, &n);
    for (int i = 0; i < n; i++) {
        const cJSON *in = s[i].item;
        const char *cmd = jstr(in, "command");
        if (!cmd[0]) cmd = jstr2(in, "CommandName", "Command");
        const char *type = jstr2(in, "type", "Type");
        int switched = strcasecmp(type, "switched") == 0 || strcasecmp(type, "activityswitched") == 0 ||
                       strcasecmp(cmd, "switched") == 0;
        int delay = strcasecmp(type, "delay") == 0 || strcmp(jstr(in, "__type"), "DelayActivityAction") == 0;
        char raw[48];
        const char *id = mapped_device(in, dev_map, raw, sizeof(raw));
        if (raw[0] && !id && strcmp(raw, "0") != 0)
            warn(warnings, "activity '%s': step '%s' names device %s, which is not in the stock files", jstr(a, "Name"), cmd, raw);
        cJSON *st = new_obj();
        const cJSON *sid = get(in, "Id");
        if (!sid || (cJSON_IsNumber(sid) && sid->valuedouble == 0)) sid = get(in, "id");
        if (sid && !(cJSON_IsNumber(sid) && sid->valuedouble == 0)) put(st, "id", clone(sid));
        else put_num(st, "id", i);
        put_str(st, "type", switched ? "Switched" : delay ? "Delay" : "Command");
        put_str(st, "deviceId", id ? id : "0");
        put_str(st, "command", switched ? "Switched" : cmd);
        put_num(st, "delay", action_delay(in, stock_action));
        put_num(st, "order", cJSON_GetArraySize(seq));
        push(seq, st);
    }
    free(s);
}

static cJSON *convert_activity(const cJSON *a, const char *id, const char *name, const cJSON *stock_devices,
                               const cJSON *devs, const cJSON *dev_map, cJSON *warnings) {
    const char *type = jstr2(a, "SuggestedDisplay", "Type");
    if (!type[0]) type = "Generic";
    const char *icon = jstr(a, "Icon");
    cJSON *act = new_obj(), *ids = new_arr(), *start = new_arr(), *stop = new_arr();
    int n = 0;
    struct sorted *roles = sort_items(get(a, "Roles"), key_role, &n);
    for (int i = 0; i < n; i++) {
        char raw[48];
        const char *did = mapped_device(roles[i].item, dev_map, raw, sizeof(raw));
        const cJSON *have;
        int seen = 0;
        cJSON_ArrayForEach(have, ids)
            if (did && strcmp(have->valuestring, did) == 0) seen = 1;
        if (did && !seen) push(ids, cJSON_CreateString(did));
        else if (raw[0] && !did)
            warn(warnings, "activity '%s': device %s is not in the stock files, left out", name, raw);
    }
    free(roles);
    add_input_steps(start, a, stock_devices, devs, dev_map, warnings);
    add_activity_steps(start, a, "startSequence", "StartSequence", "EnterActions", dev_map, warnings);
    add_activity_steps(stop, a, "stopSequence", "StopSequence", "LeaveActions", dev_map, warnings);
    put_str(act, "id", id);
    put_str(act, "name", name);
    put_str(act, "type", type);
    put_str(act, "icon", icon[0] ? icon : activity_icon(name, type));
    put_num(act, "order", jint_nz(a, "ActivityOrder", jint(get(a, "Order"), 0)));
    put(act, "deviceIds", ids);
    put(act, "startSequence", start);
    put(act, "stopSequence", stop);
    return act;
}

/* The steps whose command the device does not have: said, not removed */
static void check_steps(cJSON *warnings, const char *what, const char *name, const char *when, const cJSON *steps,
                        const char *own_id, const cJSON *devs) {
    const cJSON *st;
    cJSON_ArrayForEach(st, steps) {
        if (strcmp(jstr(st, "type"), "Command") != 0) continue;
        const char *id = jstr(st, "deviceId");
        const cJSON *dev = find_by_id(devs, id[0] ? id : own_id);
        if (dev && !command_named(get(dev, "commands"), jstr(st, "command")))
            warn(warnings, "%s '%s' %s: step '%s' not found on device '%s'", what, name, when, jstr(st, "command"),
                 jstr(dev, "name"));
    }
}

/* On a Combined device two commands may share a name on different transports: a step or key of
 * that name goes over the device's first one. NULL when the name is not shared. */
static const char *pinned_transport(const cJSON *dev, const char *command) {
    const cJSON *trs = get(dev, "transports"), *c;
    const char *first = cJSON_GetStringValue(cJSON_GetArrayItem(trs, 0));
    if (!first || !command[0] || strcmp(jstr(dev, "type"), "Combined") != 0) return NULL;
    const char *seen = NULL;
    cJSON_ArrayForEach(c, get(dev, "commands")) {
        if (strcasecmp(jstr(c, "name"), command) != 0) continue;
        const char *tr = jstr(c, "transport");
        if (!tr[0]) tr = first;
        if (seen && strcmp(seen, tr) != 0) return first;
        seen = tr;
    }
    return NULL;
}

static void pin_steps(cJSON *steps, const cJSON *dev) {
    cJSON *st;
    cJSON_ArrayForEach(st, steps) {
        const char *tr = pinned_transport(dev, jstr(st, "command"));
        if (tr && !cJSON_HasObjectItem(st, "transport")) put_str(st, "transport", tr);
    }
}

/* Every {"deviceId", "command"} in an activity or a remote map */
static void pin_transports(cJSON *node, const cJSON *devs) {
    if (cJSON_IsObject(node) && jstr(node, "deviceId")[0] && !cJSON_HasObjectItem(node, "transport")) {
        const char *tr = pinned_transport(find_by_id(devs, jstr(node, "deviceId")), jstr(node, "command"));
        if (tr) put_str(node, "transport", tr);
    }
    cJSON *child;
    cJSON_ArrayForEach(child, node) pin_transports(child, devs);
}

/* --- Time zone --- */

static void stock_time_zone(const cJSON *ctx, char *out, size_t out_sz, cJSON *warnings) {
    static const struct { const char *alias; const char *zone; } aliases[] = {
        { "asia/calcutta", "Asia/Kolkata" }, { "asia/katmandu", "Asia/Kathmandu" }, { "asia/rangoon", "Asia/Yangon" },
        { "asia/saigon", "Asia/Ho_Chi_Minh" }, { "europe/kiev", "Europe/Kyiv" },
        { "etc/utc", "UTC" }, { "etc/gmt", "UTC" }, { "gmt", "UTC" },
    };
    static const char *const keys[] = { "UserTimeZone", "TimeZone" };
    const char *first = NULL;
    for (int i = 0; i < 2; i++) {
        char name[64];
        jid(get(ctx, "Locale"), keys[i], keys[i], name, sizeof(name));
        if (!name[0]) continue;
        if (!first) first = jstr(get(ctx, "Locale"), keys[i]);
        const char *zone = NULL;
        for (size_t k = 0; k < sizeof(aliases) / sizeof(aliases[0]); k++)
            if (strcasecmp(name, aliases[k].alias) == 0) zone = aliases[k].zone;
        if (!zone) zone = timezone_iana_name(name);
        if (zone) {
            snprintf(out, out_sz, "%s", zone);
            return;
        }
    }
    if (first)
        warn(warnings, "Time zone not migrated: the Hub does not know the stock time zone '%s'; set it in the Hub settings",
             first);
}

/* --- Remote map helpers --- */

static const char *map_hub_button(const char *key) {
    static const char *const hub_buttons[] = {
        "Back", "Blue", "ChannelDown", "ChannelUp", "DirectionDown", "DirectionLeft", "DirectionRight",
        "DirectionUp", "DownArrow", "Dvr", "Exit", "FastForward", "Green", "Guide", "Ha1", "Ha2", "Ha3", "Ha4",
        "Info", "Live", "Menu", "MovieActivity", "MusicActivity", "Number0", "Number1", "Number2", "Number3",
        "Number4", "Number5", "Number6", "Number7", "Number8", "Number9", "NumberEnter", "NumberPlus", "Pause",
        "Play", "PowerOffActivity", "Record", "Red", "Rewind", "RockerDown", "RockerUp", "Select", "Stop",
        "UpArrow", "VolumeDown", "VolumeMute", "VolumeUp", "WatchTVActivity", "Yellow", NULL
    };
    static const struct { const char *alias; const char *hub; } aliases[] = {
        { "prevchannel",      "Back" },
        { "homecontrol1",     "Ha1" },
        { "homecontrol2",     "Ha2" },
        { "homecontrol3",     "Ha3" },
        { "homecontrol4",     "Ha4" },
        { "homecontrolplus",  "RockerUp" },
        { "homecontrolminus", "RockerDown" },
    };
    if (!key || !key[0]) return NULL;
    for (size_t i = 0; i < sizeof(aliases) / sizeof(aliases[0]); i++) {
        if (strcasecmp(key, aliases[i].alias) == 0) return aliases[i].hub;
    }
    for (int i = 0; hub_buttons[i]; i++) {
        if (strcasecmp(key, hub_buttons[i]) == 0) return hub_buttons[i];
    }
    return NULL;
}


static const char *gesture_key(const char *key) {
    static const char *const names[] = { "SwipeUp", "SwipeDown", "SwipeLeft", "SwipeRight", "Tap" };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if (strcasecmp(key, names[i]) == 0) return names[i];
    return NULL;
}

/* The number pad key of a pad button, by its command */
static const char *numpad_key(const char *cmd) {
    static const char *const digits[] = { "Number0", "Number1", "Number2", "Number3", "Number4", "Number5", "Number6",
                                          "Number7", "Number8", "Number9" };
    static const char *const dash[] = { "-", ".", "*", "numberplus", NULL };
    static const char *const enter[] = { "enter", "numberenter", "#", "ent", NULL };
    if (cmd[0] >= '0' && cmd[0] <= '9' && !cmd[1]) return digits[cmd[0] - '0'];
    return in_list(cmd, dash) ? "NumberPlus" : in_list(cmd, enter) ? "NumberEnter" : NULL;
}

static int parse_button_map_ident(const char *ident, char *rid, size_t rid_sz,
                                  int *kind, char *raw_ctx, size_t raw_ctx_sz) {
    /* kind: 0 = Root, 1 = Activity, 2 = Device */
    rid[0] = '\0';
    raw_ctx[0] = '\0';
    if (!ident || !ident[0]) return -1;
    size_t len = strlen(ident);
    if (len >= 4 && strcmp(ident + len - 4, "Root") == 0) {
        size_t p = len - 4;
        while (p > 0 && isdigit((unsigned char)ident[p - 1])) p--;
        size_t rlen = (len - 4) - p;
        if (rlen >= rid_sz) rlen = rid_sz - 1;
        memcpy(rid, ident + p, rlen);
        rid[rlen] = '\0';
        *kind = 0;
        snprintf(raw_ctx, raw_ctx_sz, "-1");
        return 0;
    }
    const char *act = strstr(ident, "Activity");
    const char *dev = strstr(ident, "Device");
    const char *pos = NULL;
    size_t klen = 0;
    if (act && (!dev || act > dev)) { pos = act; klen = 8; *kind = 1; }
    else if (dev) { pos = dev; klen = 6; *kind = 2; }
    if (!pos) return -1;
    const char *id_start = pos + klen;
    const char *q = id_start;
    if (*q == '-') q++;
    if (!isdigit((unsigned char)*q)) return -1;
    while (isdigit((unsigned char)*q)) q++;
    if (*q != '\0') return -1;
    size_t ilen = (size_t)(q - id_start);
    if (ilen >= raw_ctx_sz) return -1;
    memcpy(raw_ctx, id_start, ilen);
    raw_ctx[ilen] = '\0';

    const char *r_end = pos;
    const char *r_start = r_end;
    while (r_start > ident && isdigit((unsigned char)r_start[-1])) r_start--;
    size_t rlen = (size_t)(r_end - r_start);
    if (rlen >= rid_sz) rlen = rid_sz - 1;
    memcpy(rid, r_start, rlen);
    rid[rlen] = '\0';
    return 0;
}


static cJSON *button_entry(const char *dev_id, const char *command) {
    cJSON *e = new_obj();
    put_str(e, "type", "command");
    put_str(e, "action", "device_cmd");
    put_str(e, "deviceId", dev_id);
    put_str(e, "command", command);
    return e;
}

enum map_kind { MAP_ROOT, MAP_ACTIVITY, MAP_DEVICE }; /* as parse_button_map_ident() */
enum drop_reason { DROP_NO, DROP_ROOT_COMMAND, DROP_NOT_COMMAND };
enum { LEFT_GESTURES, LEFT_BUTTONS, LEFT_GESTURE_ACTIONS, LEFT_OTHER, LEFT_KINDS };

/* What a button map is converted with */
struct map_ctx {
    const cJSON *devs, *dev_map, *act_map;
    cJSON *warnings;
    enum map_kind kind;
    char label[48];
    int left[LEFT_KINDS];
};

/* One action (short, long or double press) of a stock button */
static cJSON *convert_action(struct map_ctx *m, const cJSON *act, const char *key, const char *btype, enum drop_reason *drop) {
    *drop = DROP_NO;
    if (!cJSON_IsObject(act) || !act->child) return NULL;
    const char *atype = jstr(act, "__type");
    int is_gesture = strcmp(btype, "GestureRemoteButton") == 0;
    char raw[48];
    if (strcmp(atype, "ButtonActivityAction") == 0 && (is_gesture || strcmp(btype, "HardRemoteButton") == 0)) {
        jid(act, "ActivityId-", "ActivityId-", raw, sizeof(raw));
        const char *id = id_get(m->act_map, raw);
        if (!id) {
            warn(m->warnings, "%s: %s '%s' starts unknown activity %s, skipped", m->label, is_gesture ? "gesture" : "key", key, raw);
            return NULL;
        }
        cJSON *e = new_obj();
        put_str(e, "action", "activity_start");
        put_str(e, "activityId", id);
        return e;
    }
    if (strcmp(atype, "ButtonCommandAction") != 0) {
        *drop = DROP_NOT_COMMAND;
        return NULL;
    }
    if (m->kind == MAP_ROOT) {
        *drop = DROP_ROOT_COMMAND;
        return NULL;
    }
    const char *id = mapped_device(act, m->dev_map, raw, sizeof(raw));
    const char *cmd = command_named(get(find_by_id(m->devs, id), "commands"), jstr(act, "CommandName"));
    if (cmd) return button_entry(id, cmd);
    warn(m->warnings, "%s: %s%s%scommand '%s' not found on device %s, skipped", m->label, is_gesture ? "gesture " : "",
         is_gesture ? key : "", is_gesture ? ": " : "", jstr(act, "CommandName"), id ? id : raw);
    return NULL;
}

/* The three actions of a button as one map entry, NULL when nothing is left; drop: why the short,
 * long and double press went */
static cJSON *convert_button(struct map_ctx *m, const cJSON *b, const char *key, enum drop_reason drop[3]) {
    const char *btype = jstr(b, "__type");
    cJSON *entry = convert_action(m, get(b, "ButtonAction"), key, btype, &drop[0]);
    drop[1] = drop[2] = DROP_NO;
    if (drop[0] == DROP_ROOT_COMMAND) return NULL;
    cJSON *hold = convert_action(m, get(b, "ButtonLongPressAction"), key, btype, &drop[1]);
    cJSON *twice = convert_action(m, get(b, "ButtonDoublePressAction"), key, btype, &drop[2]);
    if (!entry && (hold || twice)) entry = new_obj();
    if (hold) put(entry, "longPress", hold);
    if (twice) put(entry, "doublePress", twice);
    return entry;
}

/* A gesture binds the activity's key of the same name */
static void convert_gesture(struct map_ctx *m, const cJSON *b, cJSON *target) {
    const char *key = gesture_key(jstr(b, "ButtonKey"));
    if (jint_nz(b, "ButtonState", 1) == STOCK_GESTURE_REMOVED) return; /* cleared on the remote */
    if (m->kind != MAP_ACTIVITY || !key) {
        m->left[LEFT_GESTURES]++;
        return;
    }
    enum drop_reason drop[3];
    cJSON *entry = convert_button(m, b, key, drop);
    for (int i = 0; i < 3; i++) m->left[LEFT_GESTURE_ACTIONS] += drop[i] == DROP_NOT_COMMAND;
    if (entry) put(target, key, entry);
}

/* A touchscreen button: on the screen in the order of its group and place, or a number pad key */
struct screen_button {
    int group, index, pos;
    const char *pad_key; /* NULL: not of the number pad */
    char label[SCREEN_LABEL_MAX * 4 + 1];
    cJSON *entry;
};

static int cmp_screen(const void *a, const void *b) {
    const struct screen_button *x = a, *y = b;
    if (x->group != y->group) return x->group < y->group ? -1 : 1;
    if (x->index != y->index) return x->index < y->index ? -1 : 1;
    return x->pos - y->pos;
}

/* The first characters of a text, never a part of one */
static void copy_label(char *out, size_t out_sz, const char *s) {
    size_t n = 0;
    for (int chars = 0; s[n] && chars < SCREEN_LABEL_MAX; chars++) {
        size_t next = n + 1;
        while (((unsigned char)s[next] & 0xC0) == 0x80) next++;
        if (next >= out_sz) break;
        n = next;
    }
    memcpy(out, s, n);
    out[n] = '\0';
}

typedef struct {
    char rid[32];
    cJSON *map;    /* {"activities": {}, "devices": {}} */
    cJSON *screen; /* activity -> its screen buttons */
    int buttons;   /* screen and number pad buttons: the touchscreen remote gets the first slot */
    int pos;
} remote_entry_t;

struct remotes {
    remote_entry_t *list;
    int count;
};

static remote_entry_t *remote_of(struct remotes *r, const char *rid) {
    for (int i = 0; i < r->count; i++)
        if (strcmp(r->list[i].rid, rid) == 0) return &r->list[i];
    remote_entry_t *grown = realloc(r->list, ((size_t)r->count + 1) * sizeof(*grown));
    if (!grown) {
        s_oom = 1;
        return NULL;
    }
    r->list = grown;
    remote_entry_t *e = &grown[r->count];
    memset(e, 0, sizeof(*e));
    snprintf(e->rid, sizeof(e->rid), "%s", rid);
    e->pos = r->count++;
    e->map = new_obj();
    e->screen = new_obj();
    put(e->map, "activities", cJSON_CreateObject());
    put(e->map, "devices", cJSON_CreateObject());
    return e;
}

static int cmp_remote(const void *a, const void *b) {
    const remote_entry_t *x = a, *y = b;
    return x->buttons != y->buttons ? y->buttons - x->buttons : x->pos - y->pos;
}

static void convert_button_map(const cJSON *bm, struct remotes *remotes, struct map_ctx *m, const cJSON *start_screens) {
    const char *ident = jstr(bm, "ButtonMapIdentifier");
    char rid[32], raw[48];
    int kind = 0;
    if (parse_button_map_ident(ident, rid, sizeof(rid), &kind, raw, sizeof(raw)) != 0) return;
    m->kind = (enum map_kind)kind;
    memset(m->left, 0, sizeof(m->left));
    const char *what = m->kind == MAP_ACTIVITY ? "activity" : "device";
    const char *ctx = m->kind == MAP_ROOT ? "-1" : id_get(m->kind == MAP_ACTIVITY ? m->act_map : m->dev_map, raw);
    if (!ctx) {
        warn(m->warnings, "button map %s: unknown %s %s, skipped", ident, what, raw);
        return;
    }
    if (m->kind == MAP_ROOT) snprintf(m->label, sizeof(m->label), "root map");
    else snprintf(m->label, sizeof(m->label), "%s %s", what, ctx);
    if (!rid[0]) jid(bm, "RemoteId-", "RemoteId", rid, sizeof(rid));
    remote_entry_t *r = remote_of(remotes, rid[0] ? rid : "0");
    const cJSON *btns = get(bm, "Buttons"), *b;
    if (!r || s_oom) return;
    cJSON *section = cJSON_GetObjectItemCaseSensitive(r->map, m->kind == MAP_DEVICE ? "devices" : "activities");
    if (!cJSON_HasObjectItem(section, ctx)) put(section, ctx, cJSON_CreateObject());
    cJSON *target = cJSON_GetObjectItemCaseSensitive(section, ctx);
    int n_btns = cJSON_IsArray(btns) ? cJSON_GetArraySize(btns) : 0, n_soft = 0, pos = -1, root_commands = 0;
    struct screen_button *soft = calloc((size_t)n_btns + 1, sizeof(*soft));
    if (!soft || !target) {
        s_oom = 1;
        free(soft);
        return;
    }
    if (!n_btns) btns = NULL;
    cJSON_ArrayForEach(b, btns) {
        pos++;
        const char *btype = jstr(b, "__type"), *key = jstr(b, "ButtonKey");
        if (!cJSON_IsObject(b)) continue;
        if (strcmp(btype, "GestureRemoteButton") == 0) {
            convert_gesture(m, b, target);
            continue;
        }
        enum drop_reason drop[3];
        cJSON *entry = convert_button(m, b, key, drop);
        if (drop[0] == DROP_ROOT_COMMAND) {
            root_commands++;
            continue;
        }
        if (drop[1] == DROP_NOT_COMMAND || drop[2] == DROP_NOT_COMMAND) m->left[LEFT_BUTTONS]++;
        if (!entry) {
            const cJSON *a = get(b, "ButtonAction"), *h = get(b, "ButtonLongPressAction"), *t = get(b, "ButtonDoublePressAction");
            if (drop[0] == DROP_NOT_COMMAND || (!cJSON_GetArraySize(a) && !cJSON_GetArraySize(h) && !cJSON_GetArraySize(t)))
                m->left[LEFT_BUTTONS]++;
            continue;
        }
        if (strcmp(btype, "HardRemoteButton") == 0) {
            const char *hub_key = map_hub_button(key);
            if (gesture_key(key)) { /* a copy of the touchscreen remote's, on a remote without them */
                m->left[LEFT_GESTURES]++;
            } else if (hub_key) {
                put(target, hub_key, entry);
                continue;
            } else {
                warn(m->warnings, "%s: stock key '%s' has no hub_rf button name, skipped", m->label, key);
            }
        } else if (strcmp(btype, "SoftRemoteButton") == 0) {
            if (m->kind == MAP_ACTIVITY) {
                struct screen_button *s = &soft[n_soft++];
                s->group = jint(get(b, "FunctionGroupType"), 0);
                s->index = jint(get(get(b, "MenuItem"), "IndexInMenu"), 0);
                s->pos = pos;
                if (s->group == STOCK_NUMPAD_GROUP) s->pad_key = numpad_key(jstr(get(b, "ButtonAction"), "CommandName"));
                const char *label = jstr(b, "TextOnRemote");
                if (!label[0]) label = jstr(entry, "command");
                if (!label[0]) label = jstr(get(entry, "longPress"), "command");
                if (!label[0]) label = jstr(get(entry, "doublePress"), "command");
                copy_label(s->label, sizeof(s->label), label);
                s->entry = entry;
                continue;
            }
        } else {
            m->left[LEFT_OTHER]++;
        }
        cJSON_Delete(entry);
    }

    /* A pad button binds its key. A hard key of that name wins, and of two pad buttons the last
     * one; a button that gets no key stays on the screen. */
    int digits = 0;
    for (int i = n_soft - 1; i >= 0; i--) {
        struct screen_button *s = &soft[i];
        if (!s->pad_key || cJSON_HasObjectItem(target, s->pad_key)) continue;
        put(target, s->pad_key, s->entry);
        s->entry = NULL;
        r->buttons++;
        if (isdigit((unsigned char)s->pad_key[strlen(s->pad_key) - 1])) digits = 1;
    }
    static const char *const pad_screens[] = { "favorites", "numpad", "numberpad", NULL };
    if (m->kind == MAP_ACTIVITY && digits && in_list(jstr(start_screens, ctx), pad_screens)) put_str(target, "startPage", "numpad");
    qsort(soft, (size_t)n_soft, sizeof(*soft), cmp_screen);
    cJSON *screen = new_arr();
    for (int i = 0; i < n_soft; i++) {
        if (!soft[i].entry) continue;
        put_str(soft[i].entry, "label", soft[i].label);
        push(screen, soft[i].entry);
    }
    free(soft);
    if (cJSON_GetArraySize(screen)) {
        put(r->screen, ctx, screen);
    } else {
        cJSON_Delete(screen);
        /* nothing to import counts as no map: an activity then gets the default keys */
        if (!target->child) cJSON_DeleteItemFromObjectCaseSensitive(section, ctx);
    }
    if (root_commands)
        warn(m->warnings, "stock remote %s: %d device command key(s) of its root map not imported: hub_rf would send them in "
             "every activity that leaves the key unmapped", r->rid, root_commands);
    static const char *const left_names[] = { "gestures", "non-command buttons", "non-command gestures", "other buttons" };
    char *left = NULL;
    for (int i = 0; i < LEFT_KINDS; i++)
        if (m->left[i]) text_add(&left, "%s%d %s", left ? ", " : "", m->left[i], left_names[i]);
    if (left) warn(m->warnings, "%s: not supported by hub_rf, dropped: %s", m->label, left);
    free(left);
}

/* The screen buttons a config push has room for */
static void add_screen_buttons(remote_entry_t *r, cJSON *warnings) {
    int n = cJSON_GetArraySize(r->screen);
    int room = n ? SCREEN_BUTTONS_PER_REMOTE / n : 0;
    if (room < 1) room = 1;
    cJSON *acts = cJSON_GetObjectItemCaseSensitive(r->map, "activities");
    while (r->screen && r->screen->child) {
        cJSON *list = cJSON_DetachItemFromArray(r->screen, 0);
        int size = cJSON_GetArraySize(list);
        char id[32];
        snprintf(id, sizeof(id), "%s", list->string ? list->string : "");
        r->buttons += size;
        if (size > room)
            warn(warnings, "activity %s: %d screen buttons, kept the first %d (config push limit %d per remote)", id, size,
                 room, SCREEN_BUTTONS_PER_REMOTE);
        for (; size > room; size--) cJSON_DeleteItemFromArray(list, size - 1);
        if (!cJSON_HasObjectItem(acts, id)) put(acts, id, cJSON_CreateObject());
        put(cJSON_GetObjectItemCaseSensitive(acts, id), "screen_buttons", list);
    }
}

/* The keys of an activity without a stock map: volume on the Volume role's device, channels and
 * digits on the ChannelChanging role's, the others on the main device; else the first device of
 * the activity with the command */
static cJSON *default_keys(const cJSON *act, const cJSON *roles, const cJSON *devs) {
    static const char *const main_roles[] = { "PlayGameActivityRole", "PlayMovieActivityRole", "PlayMusicActivityRole",
                                              "SmartTVActivityRole", "ChannelChangingActivityRole", "DisplayActivityRole", NULL };
    enum who { MAIN, VOLUME, CHANNEL, PAD };
    static const struct { const char *key; enum who who; const char *cmds[4]; } keys[] = {
        { "VolumeUp", VOLUME, { "VolumeUp" } }, { "VolumeDown", VOLUME, { "VolumeDown" } },
        { "VolumeMute", VOLUME, { "Mute", "VolumeMute" } },
        { "ChannelUp", CHANNEL, { "ChannelUp", "PageUp" } }, { "ChannelDown", CHANNEL, { "ChannelDown", "PageDown" } },
        { "DirectionUp", MAIN, { "DirectionUp" } }, { "DirectionDown", MAIN, { "DirectionDown" } },
        { "DirectionLeft", MAIN, { "DirectionLeft" } }, { "DirectionRight", MAIN, { "DirectionRight" } },
        { "Select", MAIN, { "Select", "OK" } }, { "Back", MAIN, { "Back", "Return", "PrevChannel" } },
        { "Exit", MAIN, { "Exit" } }, { "Menu", MAIN, { "Menu" } }, { "Guide", MAIN, { "Guide" } }, { "Info", MAIN, { "Info" } },
        { "Play", MAIN, { "Play" } }, { "Pause", MAIN, { "Pause" } }, { "Stop", MAIN, { "Stop" } },
        { "Rewind", MAIN, { "Rewind" } }, { "FastForward", MAIN, { "FastForward" } }, { "Record", MAIN, { "Record" } },
        { "Dvr", MAIN, { "DVR" } }, { "Live", MAIN, { "Live", "LiveTV" } }, { "Red", MAIN, { "Red" } },
        { "Green", MAIN, { "Green" } }, { "Yellow", MAIN, { "Yellow" } }, { "Blue", MAIN, { "Blue" } },
        { "Number0", CHANNEL, { "0" } }, { "Number1", CHANNEL, { "1" } }, { "Number2", CHANNEL, { "2" } },
        { "Number3", CHANNEL, { "3" } }, { "Number4", CHANNEL, { "4" } }, { "Number5", CHANNEL, { "5" } },
        { "Number6", CHANNEL, { "6" } }, { "Number7", CHANNEL, { "7" } }, { "Number8", CHANNEL, { "8" } },
        { "Number9", CHANNEL, { "9" } },
        /* the dash and Enter go with the digits: on their device, none without them */
        { "NumberPlus", PAD, { "-", ".", "*", "NumberPlus" } }, { "NumberEnter", PAD, { "Enter", "NumberEnter", "#", "ENT" } },
    };
    const char *main_dev = NULL, *pad_dev = NULL;
    for (int i = 0; main_roles[i] && !main_dev; i++)
        if (find_by_id(devs, id_get(roles, main_roles[i]))) main_dev = id_get(roles, main_roles[i]);
    cJSON *out = new_obj();
    for (size_t k = 0; k < sizeof(keys) / sizeof(keys[0]); k++) {
        const char *first = main_dev;
        if (keys[k].who == VOLUME) first = id_get(roles, "VolumeActivityRole");
        if (keys[k].who == CHANNEL && id_get(roles, "ChannelChangingActivityRole")) first = id_get(roles, "ChannelChangingActivityRole");
        if (keys[k].who == PAD) first = pad_dev;
        const cJSON *next = keys[k].who == PAD ? NULL : cJSON_GetArrayItem(get(act, "deviceIds"), 0);
        const char *id = first, *cmd = NULL;
        while (!cmd) {
            const cJSON *cmds = get(find_by_id(devs, id), "commands");
            for (int c = 0; c < 4 && keys[k].cmds[c] && !cmd; c++) cmd = command_named(cmds, keys[k].cmds[c]);
            if (cmd || !next) break;
            id = next->valuestring;
            next = next->next;
        }
        if (!cmd) continue;
        put(out, keys[k].key, button_entry(id, cmd));
        if (!pad_dev && strncmp(keys[k].key, "Number", 6) == 0) pad_dev = id;
    }
    return out;
}

/* The slots' maps: the stock remotes, the one with the touchscreen first, and default keys for the
 * new activities (acts from first_new) they have no map for. Without a stock map the first two
 * slots, the remote and the Companion, get the default keys. */
static void convert_maps(const cJSON *map_list, struct map_ctx *m, const cJSON *start_screens, const cJSON *roles,
                         const cJSON *acts, int first_new, stock_migrate_result_t *out) {
    struct remotes remotes = { 0 };
    const cJSON *bm;
    cJSON_ArrayForEach(bm, get(map_list, "ButtonMaps")) convert_button_map(bm, &remotes, m, start_screens);
    for (int i = 0; i < remotes.count; i++) add_screen_buttons(&remotes.list[i], out->warnings);
    if (remotes.count > 1) qsort(remotes.list, (size_t)remotes.count, sizeof(*remotes.list), cmp_remote);
    for (int i = 0; i < remotes.count || i < 2; i++) {
        cJSON *map = NULL;
        if (i < remotes.count) {
            map = remotes.list[i].map;
            cJSON_Delete(remotes.list[i].screen);
            if (i >= REMOTE_SLOT_MAX) {
                warn(out->warnings, "stock remote %s: only %d RF slots are imported, map skipped", remotes.list[i].rid, REMOTE_SLOT_MAX);
                cJSON_Delete(map);
                continue;
            }
        } else {
            map = new_obj();
            put(map, "activities", cJSON_CreateObject());
            put(map, "devices", cJSON_CreateObject());
        }
        put_str(map, "remote", i == 0 ? "Harmony Remote" : "Harmony Companion");
        cJSON *sec = cJSON_GetObjectItemCaseSensitive(map, "activities");
        int n = 0;
        const cJSON *act;
        cJSON_ArrayForEach(act, acts) {
            if (n++ >= first_new && !cJSON_HasObjectItem(sec, jstr(act, "id")))
                put(sec, jstr(act, "id"), default_keys(act, cJSON_GetObjectItemCaseSensitive(roles, jstr(act, "id")), m->devs));
        }
        pin_transports(map, m->devs);
        out->remote_maps[i] = map;
        out->remote_map_count = i + 1;
    }
    free(remotes.list);
}

/* --- Merge remote map helper --- */

cJSON *stock_migrate_merge_remote_map(const cJSON *existing, const cJSON *src) {
    if (!src || !cJSON_IsObject(src)) return existing ? cJSON_Duplicate(existing, 1) : NULL;
    if (!existing || !cJSON_IsObject(existing)) return cJSON_Duplicate(src, 1);
    cJSON *out = cJSON_Duplicate(existing, 1);
    if (!out) return NULL;
    const char *sections[2] = { "activities", "devices" };
    for (int s = 0; s < 2; s++) {
        const cJSON *ssec = cJSON_GetObjectItemCaseSensitive(src, sections[s]);
        if (!ssec || !cJSON_IsObject(ssec)) continue;
        cJSON *osec = cJSON_GetObjectItemCaseSensitive(out, sections[s]);
        if (!osec || !cJSON_IsObject(osec)) {
            cJSON_DeleteItemFromObjectCaseSensitive(out, sections[s]);
            cJSON_AddItemToObject(out, sections[s], cJSON_Duplicate(ssec, 1));
            continue;
        }
        const cJSON *entry = NULL;
        cJSON_ArrayForEach(entry, ssec) {
            if (!entry->string) continue;
            if (!cJSON_GetObjectItemCaseSensitive(osec, entry->string)) {
                cJSON_AddItemToObject(osec, entry->string, cJSON_Duplicate(entry, 1));
            }
        }
    }
    return out;
}

/* --- The whole import --- */

void stock_migrate_result_free(stock_migrate_result_t *res) {
    if (!res) return;
    cJSON_Delete(res->devices);
    cJSON_Delete(res->activities);
    for (int i = 0; i < REMOTE_SLOT_MAX; i++) cJSON_Delete(res->remote_maps[i]);
    cJSON_Delete(res->warnings);
    memset(res, 0, sizeof(*res));
}

static void convert_devices(const stock_migrate_in_t *in, const cJSON *stock_devices, cJSON *devs, cJSON *dev_map,
                            stock_migrate_result_t *out) {
    const cJSON *hub_devs = get(in->hub_devices, "devices"), *item;
    long next_id = in->merge ? max_id(hub_devs) + 1 : 1;
    cJSON_ArrayForEach(item, stock_devices) {
        const cJSON *d = get(item, "Device");
        char raw[48], id[32];
        jid(d, "Id-", "Id", raw, sizeof(raw));
        if (!raw[0] || id_get(dev_map, raw)) continue;
        const char *name = jstr2(d, "Name", "FriendlyName");
        if (!name[0]) name = "Device";
        const cJSON *match = in->merge ? match_by_name(hub_devs, name, dev_map) : NULL;
        if (match) {
            put_str(dev_map, raw, jstr(match, "id"));
            out->skipped_devices++;
            continue;
        }
        do {
            snprintf(id, sizeof(id), "%ld", next_id++);
        } while (ha_has(hub_devs, id) || id_retired(in->retired_ids, id));
        put_str(dev_map, raw, id);
        char *free_name = NULL;
        text_add(&free_name, "%s", name);
        for (int n = 2; free_name && ha_has(hub_devs, free_name); n++) {
            free(free_name);
            free_name = NULL;
            text_add(&free_name, "%s %d", name, n);
        }
        if (free_name && strcmp(free_name, name) != 0)
            warn(out->warnings, "device '%s' is imported as '%s': a Home Assistant device has its name", name, free_name);
        cJSON *dev = convert_device(item, id, free_name ? free_name : name, out);
        free(free_name);
        push(devs, dev);
        out->added_devices++;
    }
}

static void convert_activities(const stock_migrate_in_t *in, const cJSON *stock_devices, const cJSON *devs,
                               const cJSON *dev_map, cJSON *acts, cJSON *act_map, cJSON *roles, cJSON *start_screens,
                               stock_migrate_result_t *out) {
    const cJSON *hub_acts = get(in->hub_activities, "activities"), *entry;
    const cJSON *list = cJSON_IsArray(in->activity_list) ? in->activity_list : get(in->activity_list, "Activities");
    long next_id = in->merge ? max_id(hub_acts) + 1 : 1;
    cJSON_ArrayForEach(entry, list) {
        const cJSON *a = cJSON_IsObject(get(entry, "Activity")) ? get(entry, "Activity") : entry;
        char raw[48], id[32];
        jid(a, "Id-", "Id", raw, sizeof(raw));
        if (!raw[0] || strcmp(raw, "0") == 0 || id_get(act_map, raw)) continue;
        int off = strcmp(raw, "-1") == 0;
        const char *name = jstr(a, "Name");
        if (!name[0]) name = off ? "PowerOff" : "Activity";
        const cJSON *match = !in->merge ? NULL : off ? find_by_id(hub_acts, "-1") : match_by_name(hub_acts, name, act_map);
        snprintf(id, sizeof(id), "%s", match ? jstr(match, "id") : "-1");
        if (!match && !off) snprintf(id, sizeof(id), "%ld", next_id++);
        put_str(act_map, raw, id);
        if (jstr(a, "StartScreen")[0]) put_str(start_screens, id, jstr(a, "StartScreen"));
        if (match) {
            out->skipped_activities++;
            continue;
        }
        cJSON *by_type = new_obj();
        int n = 0;
        struct sorted *r = sort_items(get(a, "Roles"), key_role, &n);
        for (int i = 0; i < n; i++) {
            char dev_raw[48];
            const char *did = mapped_device(r[i].item, dev_map, dev_raw, sizeof(dev_raw)), *type = jstr(r[i].item, "__type");
            if (did && type[0] && !cJSON_HasObjectItem(by_type, type)) put_str(by_type, type, did);
        }
        free(r);
        put(roles, id, by_type);
        push(acts, convert_activity(a, id, name, stock_devices, devs, dev_map, out->warnings));
        out->added_activities++;
    }
}

int stock_migrate_run(const stock_migrate_in_t *in, stock_migrate_result_t *out, char *err, size_t err_sz) {
    memset(out, 0, sizeof(*out));
    s_oom = 0;
    const cJSON *stock_devices = get(in->device_list, "DevicesWithFeatures");
    if (!cJSON_IsArray(stock_devices)) {
        snprintf(err, err_sz, "device_list has no DevicesWithFeatures list (DeviceList.json)");
        return -1;
    }
    if (in->activity_list && !cJSON_IsArray(in->activity_list) && !cJSON_IsArray(get(in->activity_list, "Activities"))) {
        snprintf(err, err_sz, "activity_list has no Activities list (ActivityList.json)");
        return -1;
    }
    if (in->map_list && !cJSON_IsArray(get(in->map_list, "ButtonMaps"))) {
        snprintf(err, err_sz, "map_list has no ButtonMaps list (MapList.json)");
        return -1;
    }
    if (in->context && !cJSON_IsObject(in->context)) {
        snprintf(err, err_sz, "context must be an object (Context.json)");
        return -1;
    }

    const cJSON *hub_devs = get(in->hub_devices, "devices"), *hub_acts = get(in->hub_activities, "activities"), *it;
    cJSON *devs = in->merge && hub_devs ? clone(hub_devs) : new_arr();
    cJSON *acts = in->merge && hub_acts ? clone(hub_acts) : new_arr();
    int old_devs = cJSON_GetArraySize(devs), old_acts = cJSON_GetArraySize(acts), n = 0;
    cJSON *dev_map = new_obj(), *act_map = new_obj(), *roles = new_obj(), *start_screens = new_obj();
    out->warnings = new_arr();
    out->devices = new_obj();
    out->activities = new_obj();

    if (!in->activity_list) warn(out->warnings, "ActivityList.json not given: no activities and no remote maps migrated");
    convert_devices(in, stock_devices, devs, dev_map, out);
    convert_activities(in, stock_devices, devs, dev_map, acts, act_map, roles, start_screens, out);
    cJSON *d;
    cJSON_ArrayForEach(d, devs) {
        if (n++ < old_devs) continue;
        check_steps(out->warnings, "device", jstr(d, "name"), "power on", get(d, "powerOnSequence"), jstr(d, "id"), devs);
        check_steps(out->warnings, "device", jstr(d, "name"), "power off", get(d, "powerOffSequence"), jstr(d, "id"), devs);
        pin_steps(cJSON_GetObjectItemCaseSensitive(d, "powerOnSequence"), d);
        pin_steps(cJSON_GetObjectItemCaseSensitive(d, "powerOffSequence"), d);
    }
    n = 0;
    cJSON_ArrayForEach(d, acts) {
        if (n++ < old_acts) continue;
        check_steps(out->warnings, "activity", jstr(d, "name"), "start", get(d, "startSequence"), "", devs);
        check_steps(out->warnings, "activity", jstr(d, "name"), "stop", get(d, "stopSequence"), "", devs);
        pin_transports(d, devs);
    }
    if (in->activity_list) {
        struct map_ctx m = { .devs = devs, .dev_map = dev_map, .act_map = act_map, .warnings = out->warnings };
        convert_maps(in->map_list, &m, start_screens, roles, acts, old_acts, out);
    }
    if (in->context) stock_time_zone(in->context, out->timezone, sizeof(out->timezone), out->warnings);

    cJSON_ArrayForEach(it, devs) out->device_count += !is_ha(it);
    out->activity_count = cJSON_GetArraySize(acts);
    put(out->devices, "devices", devs);
    put(out->activities, "activities", acts);
    cJSON_Delete(dev_map);
    cJSON_Delete(act_map);
    cJSON_Delete(roles);
    cJSON_Delete(start_screens);
    if (s_oom || out->added_devices + out->skipped_devices == 0) {
        snprintf(err, err_sz, "%s", s_oom ? "out of memory" : "DeviceList.json has no devices");
        stock_migrate_result_free(out);
        return s_oom ? -2 : -1;
    }
    return 0;
}
