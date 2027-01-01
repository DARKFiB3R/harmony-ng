/* Plugins on the network disk (docs/NET_DISK.md): plugins/<id> is a link to NET_DISK_DIR/plugins/<id>,
 * and NET_DISK_DIR itself a link that is there only while the disk answers. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "cJSON.h"
#include "config_store.h"
#include "icon_trim.h"
#include "plugin_mgr.h"

#define MNT HARMONY_PLUGIN_ROOT "/mnt"

/* config_store.c is not linked: one device, which uses the plugin, so that it starts by itself */
const cJSON *config_store_devices_acquire(cfg_snap_t **snap) {
    cJSON *root = cJSON_Parse("{\"devices\": [{\"id\": \"d1\", \"plugin\": \"demo\"}]}");
    *snap = (cfg_snap_t *)root;
    return root;
}
const cJSON *config_store_devices_acquire_now(cfg_snap_t **snap) { return config_store_devices_acquire(snap); }
void config_store_release(cfg_snap_t **snap) {
    cJSON_Delete((cJSON *)*snap);
    *snap = NULL;
}

static void sh(const char *cmd) { assert(system(cmd) == 0); }

static int away(const char *id) {
    int v = -1;
    cJSON *l = plugin_mgr_get_installed_json(), *i;
    cJSON_ArrayForEach(i, l)
        if (!strcmp(cJSON_GetObjectItem(i, "id")->valuestring, id))
            v = cJSON_IsTrue(cJSON_GetObjectItem(i, "net_disk_away"));
    cJSON_Delete(l);
    return v;
}

static int runs_within(int want, int seconds) {
    for (int i = 0; i < seconds * 10; i++) {
        plugin_mgr_tick();
        if (i % 10 == 0) plugin_mgr_watchdog_tick();
        if ((plugin_mgr_is_running("demo") > 0) == want) return 1;
        usleep(100000);
    }
    return 0;
}

int main(void) {
    sh("rm -rf '" HARMONY_PLUGIN_ROOT "' && mkdir -p '" HARMONY_PLUGINS_DIR "' '" MNT "/plugins/demo/bin'");
    sh("cd '" MNT "/plugins/demo' && printf '#!/bin/sh\\nexec sleep 60\\n' > bin/drv && chmod +x bin/drv && "
       "echo '{\"id\": \"demo\", \"name\": \"Demo\", \"version\": \"1\", \"entrypoint\": \"bin/drv\"}' > manifest.json");
    assert(symlink(NET_DISK_DIR "/plugins/demo", HARMONY_PLUGINS_DIR "/demo") == 0);

    /* the Hub starts before the disk is there */
    plugin_mgr_init();
    assert(away("demo") == 1);
    assert(!runs_within(1, 2));

    /* it starts with the disk, stops when the disk goes, and starts again */
    assert(symlink(MNT, NET_DISK_DIR) == 0);
    assert(runs_within(1, 5) && away("demo") == 0);
    assert(unlink(NET_DISK_DIR) == 0);
    assert(runs_within(0, 3) && away("demo") == 1);
    assert(symlink(MNT, NET_DISK_DIR) == 0);
    assert(runs_within(1, 5));

    /* uninstalling while the disk is away takes the link; net_disk.sh removes the files */
    assert(unlink(NET_DISK_DIR) == 0);
    assert(runs_within(0, 3));
    assert(plugin_mgr_uninstall("demo") == 0);
    struct stat st;
    assert(lstat(HARMONY_PLUGINS_DIR "/demo", &st) != 0 && away("demo") == -1);

    /* any other link is no plugin */
    assert(symlink(MNT "/plugins/demo", HARMONY_PLUGINS_DIR "/other") == 0);
    assert(plugin_mgr_uninstall("other") == PLUGIN_ERR_NOT_FOUND);
    plugin_mgr_shutdown();
    printf("test_plugin_net_disk: OK\n");
    return 0;
}
