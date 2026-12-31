#ifndef RF_CONFIG_PUSH_H
#define RF_CONFIG_PUSH_H

#include "rf_state.h"
#include "cJSON.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Raise it when a push says something new about the same settings: the remotes then ask for one push
 * after the update (rf_config_version_load()). 1: RF_ACT_FLAG_MUSIC. */
#define RF_PUSH_REVISION 1

void *config_push_worker(void *arg);
/* A push runs, or the one that ran is about to run again (POST /api/rf/restart waits) */
bool rf_config_push_active(void);
/* A push skipped while a remote update was prepared or sent is started once the update ended
 * without installing (an installed update makes the remote ask for a push itself). Called once a second
 * from the main loop; 1 when it started the push. */
int rf_config_push_retry_skipped(void);

/* What the maps of the paired touchscreen remotes say about their lists (remote_lists.h), copied: list[slot - 1]
 * has NULL for what the map does not have, and for a slot without such a remote. Load it with g_map_lock held. */
enum { RF_SLOT_GROUPS, RF_SLOT_HIDDEN_DEVS, RF_SLOT_HIDDEN_ACTS, RF_SLOT_LISTS };
typedef struct {
    cJSON *list[MAX_PAIRED_REMOTES][RF_SLOT_LISTS];
    bool screen[MAX_PAIRED_REMOTES]; /* the slot has a touchscreen remote */
} rf_slot_lists_t;
void rf_slot_lists_load(rf_slot_lists_t *lists);
void rf_slot_lists_free(rf_slot_lists_t *lists);

/* The devices a push sends, from devices.json's list: the other devices first, then the exported
 * HomeAssistant ones, up to RF_MAX_DEVICES in all (docs/HARMONY_RF_PROTOCOL.md 5.3). One
 * that every touchscreen remote hides takes no room. *plain_count is where the second kind starts;
 * ha_left_out (may be NULL) counts those with no room. */
int rf_push_devices(const cJSON *devs_arr, const rf_slot_lists_t *lists, const cJSON **out, char ids[][32], int *plain_count,
                    int *ha_left_out);
/* The slot's order of them: order[p] is the index of the device at position p. Only the devices
 * the remote takes: not the ones its map hides, the HomeAssistant ones with RF_CAP_HA_DEVICES,
 * RF_LEGACY_MAX_DEVICES in all without RF_CAP_ACT_UI_OPTS. Returns how many. Call with g_map_lock held. */
int rf_push_device_order(uint8_t slot, const cJSON *map, const rf_slot_lists_t *lists, char ids[][32], int plain_count,
                         int dev_count, uint8_t *order);

#ifdef __cplusplus
}
#endif

#endif /* RF_CONFIG_PUSH_H */
