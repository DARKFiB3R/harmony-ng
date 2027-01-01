/* plugin_mgr.c with a manifest cache of 2 (-DMAX_PLUGIN_META=2) and 3 plugins: the one the cache
 * does not hold is read from its folder, so its on_demand and enabled state are still known */
#include "config_store.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

#include "cJSON.h"
#include "plugin_mgr.h"

/* config_store.c is not linked: no devices */
const cJSON *config_store_devices_acquire(cfg_snap_t **snap) { *snap = NULL; return NULL; }
const cJSON *config_store_devices_acquire_now(cfg_snap_t **snap) { *snap = NULL; return NULL; }
void config_store_release(cfg_snap_t **snap) { *snap = NULL; }

static void plugin(const char *id, const char *manifest) {
    char cmd[512];
    snprintf(cmd, sizeof(cmd), "mkdir -p '%s/%s/bin' && printf '#!/bin/sh\\nexit 0\\n' > '%s/%s/bin/drv' && chmod +x '%s/%s/bin/drv'",
             HARMONY_PLUGINS_DIR, id, HARMONY_PLUGINS_DIR, id, HARMONY_PLUGINS_DIR, id);
    assert(system(cmd) == 0);
    char path[256];
    snprintf(path, sizeof(path), "%s/%s/manifest.json", HARMONY_PLUGINS_DIR, id);
    FILE *f = fopen(path, "w");
    assert(f);
    fputs(manifest, f);
    fclose(f);
}

int main(void) {
    assert(system("rm -rf '" HARMONY_PLUGIN_ROOT "' '" HARMONY_PLUGINS_RUN_DIR "' && mkdir -p '" HARMONY_PLUGINS_DIR "'") == 0);
    plugin("od-a", "{\"id\": \"od-a\", \"version\": \"1\", \"entrypoint\": \"bin/drv\", \"on_demand\": true, \"device_definition\": {\"default_commands\": [{\"name\": \"L\", \"kind\": \"slider\"}]}}\n");
    plugin("od-b", "{\"id\": \"od-b\", \"version\": \"1\", \"entrypoint\": \"bin/drv\", \"on_demand\": true, \"device_definition\": {\"default_commands\": [{\"name\": \"L\", \"kind\": \"slider\"}]}}\n");
    plugin("od-c", "{\"id\": \"od-c\", \"version\": \"1\", \"entrypoint\": \"bin/drv\", \"on_demand\": true, \"device_definition\": {\"default_commands\": [{\"name\": \"L\", \"kind\": \"slider\"}]}}\n");
    plugin_mgr_init();
    assert(plugin_mgr_is_on_demand("od-a") && plugin_mgr_is_on_demand("od-b") && plugin_mgr_is_on_demand("od-c"));
    assert(!plugin_mgr_is_on_demand("od-none"));
    /* the sliders of each too, also of the one without room in the cache */
    cmd_control_value_t taken;
    cJSON *half = cJSON_CreateNumber(50);
    assert(plugin_mgr_control_value("od-a", "PLUGIN:od-a:L", half, NULL, 0, &taken) == CMD_VALUE_OK && taken.number == 50);
    assert(plugin_mgr_control_value("od-b", "PLUGIN:od-b:L", half, NULL, 0, &taken) == CMD_VALUE_OK);
    assert(plugin_mgr_control_value("od-c", "PLUGIN:od-c:L", half, NULL, 0, &taken) == CMD_VALUE_OK);
    assert(plugin_mgr_control_value("od-none", "PLUGIN:od-none:L", half, NULL, 0, &taken) == CMD_VALUE_NOT_INSTALLED);
    cJSON_Delete(half);
    plugin_mgr_shutdown();
    assert(system("rm -rf '" HARMONY_PLUGIN_ROOT "' '" HARMONY_PLUGINS_RUN_DIR "'") == 0);
    printf("test_plugin_meta_cache: OK\n");
    return 0;
}
