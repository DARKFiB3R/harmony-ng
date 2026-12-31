#ifndef REMOTE_LISTS_H
#define REMOTE_LISTS_H

/* What the lists of a touchscreen remote show, at the top level of its map remote_slot<N>_map.json
 * (docs/API.md 7.6):
 *   "deviceGroups": [{"name": "Lights", "icon": "bulb_on.png", "devices": ["6", "8"]}]. A group is
 *     where its first device is; a device in two is in the first one. A device in none stays in the list itself.
 *   "hiddenDevices": ["6"], "hiddenActivities": ["1"]: the ones this remote leaves out of its lists.
 * hub_rf reads them for a config push (rf_config_push.c). They bind nothing, so a device in them can be
 * deleted; a deletion takes it out of them (http_api_devices.c), a combine puts the new one there
 * (device_combine.c). */

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "cJSON.h"

#define REMOTE_LIST_GROUPS      "deviceGroups"
#define REMOTE_LIST_HIDDEN_DEVS "hiddenDevices"
#define REMOTE_LIST_HIDDEN_ACTS "hiddenActivities"

/* An entry of a list of ids: a string as is, a number as a whole one. false for anything else. */
static inline bool remote_list_id(const cJSON *e, char *out, size_t size) {
    out[0] = '\0';
    if (cJSON_IsString(e)) snprintf(out, size, "%s", e->valuestring);
    else if (cJSON_IsNumber(e)) snprintf(out, size, "%ld", (long)e->valuedouble);
    return out[0] != '\0';
}

/* Whether a list of ids names id */
static inline bool remote_list_names(const cJSON *list, const char *id) {
    const cJSON *e = NULL;
    if (cJSON_IsArray(list)) {
        cJSON_ArrayForEach(e, list) {
            char own[32];
            if (remote_list_id(e, own, sizeof(own)) && strcmp(own, id) == 0) return true;
        }
    }
    return false;
}

#endif /* REMOTE_LISTS_H */
