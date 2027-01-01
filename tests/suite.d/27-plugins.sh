# Plugins: BLE advertising payload, plugin manager (install checks, manifest validation, lifecycle) and
# device save over the API, IR alternative of a plugin command
build_test -Wall -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_ble_adv_payload" "$SCRIPT_DIR/test_ble_adv_payload.c" && "$BUILD_DIR/test_ble_adv_payload"
# the sliders and selects of a manifest: refused entries, the step a value is moved to
build_test -Wall -Wextra -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_cmd_control" "$SCRIPT_DIR/test_cmd_control.c" "$REPO_ROOT/payload/source/cJSON.c" -lm && "$BUILD_DIR/test_cmd_control"
# hub_rf adds them to its device list, and notices a manifest that changed
build_test -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -I"$REPO_ROOT/payload/source" -DHARMONY_PLUGIN_ROOT="\"$BUILD_DIR/rf_controls_root\"" -o "$BUILD_DIR/test_rf_plugin_controls" "$SCRIPT_DIR/test_rf_plugin_controls.c" "$REPO_ROOT"/payload/source/{rf_plugin_controls,cJSON}.c -lm && "$BUILD_DIR/test_rf_plugin_controls"
# plugin sockets in a short folder of this checkout (a socket path has 108 bytes); a 3 s
# SIGTERM grace keeps the test short
PLUGIN_TEST_RUN="/tmp/hhp-$(printf '%s' "$BUILD_DIR" | sha1sum | cut -c1-8)-t"
build_test -Wall -O2 -I"$REPO_ROOT/payload/source" -DOTA_EXTRA_PUBKEY="$(cat "$SCRIPT_DIR/ota_test_pubkey.txt")" -DHARMONY_PLUGIN_ROOT="\"$BUILD_DIR/plugin_root\"" -DHARMONY_PLUGINS_RUN_DIR="\"$PLUGIN_TEST_RUN\"" -DHARMONY_DEFAULT_REPO_URL="\"http://127.0.0.1:9988/repository.json\"" -DHARMONY_OLD_REPO_URL="\"http://127.0.0.1:9988/old/repository.json\"" -DPLUGIN_UPDATE_TESTS -Wl,--wrap=statvfs,--wrap=statfs,--wrap=link,--wrap=rename,--wrap=fork -DPLUGIN_MOUNTINFO_PATH="\"$BUILD_DIR/plugin_mountinfo\"" -DPLUGIN_TERM_GRACE_S=3 -DPLUGIN_ON_DEMAND_MAX_RUN_S=2 -DOD_QUEUE_MAX_AGE_MS=4000 -DPLUGIN_TMP_STATFS_PATH="\"/proc\"" -DPLUGIN_MEMINFO_PATH="\"$BUILD_DIR/plugin_meminfo\"" -DHARMONY_MODPROBE="\"$BUILD_DIR/plugin_root/modprobe\"" -DHARMONY_MODULES_DEP="\"$BUILD_DIR/plugin_root/modules.dep\"" -DHARMONY_IPV6_PROC="\"$BUILD_DIR/plugin_root/no_if_inet6\"" -o "$BUILD_DIR/test_plugin_mgr" "$SCRIPT_DIR/test_plugin_mgr.c" "$REPO_ROOT/payload/source/plugin_mgr.c" "$REPO_ROOT/payload/source/http_util.c" "$REPO_ROOT/payload/source/sha256.c" "$REPO_ROOT/payload/source/ota_verify.c" "$REPO_ROOT/payload/source/tweetnacl.c" "$REPO_ROOT/payload/source/cJSON.c" -lm -lpthread && "$BUILD_DIR/test_plugin_mgr"
# more plugins than the manifest cache holds: the others are read from their folders
build_test -Wall -O2 -I"$REPO_ROOT/payload/source" -DHARMONY_PLUGIN_ROOT="\"$BUILD_DIR/meta_root\"" -DHARMONY_PLUGINS_RUN_DIR="\"$PLUGIN_TEST_RUN-m\"" -DMAX_PLUGIN_META=2 -o "$BUILD_DIR/test_plugin_meta_cache" "$SCRIPT_DIR/test_plugin_meta_cache.c" "$REPO_ROOT/payload/source/plugin_mgr.c" "$REPO_ROOT/payload/source/http_util.c" "$REPO_ROOT/payload/source/sha256.c" "$REPO_ROOT/payload/source/ota_verify.c" "$REPO_ROOT/payload/source/tweetnacl.c" "$REPO_ROOT/payload/source/cJSON.c" -lm -lpthread && "$BUILD_DIR/test_plugin_meta_cache"
# plugins on the network disk (docs/NET_DISK.md): links that lead nowhere while the disk is away
build_test -Wall -O2 -I"$REPO_ROOT/payload/source" -DHARMONY_PLUGIN_ROOT="\"$BUILD_DIR/disk_root\"" -DHARMONY_PLUGINS_RUN_DIR="\"$PLUGIN_TEST_RUN-d\"" -DNET_DISK_DIR="\"$BUILD_DIR/disk_root/netdisk\"" -DPLUGIN_TERM_GRACE_S=1 -o "$BUILD_DIR/test_plugin_net_disk" "$SCRIPT_DIR/test_plugin_net_disk.c" "$REPO_ROOT/payload/source/plugin_mgr.c" "$REPO_ROOT/payload/source/http_util.c" "$REPO_ROOT/payload/source/sha256.c" "$REPO_ROOT/payload/source/ota_verify.c" "$REPO_ROOT/payload/source/tweetnacl.c" "$REPO_ROOT/payload/source/cJSON.c" -lm -lpthread && "$BUILD_DIR/test_plugin_net_disk"
# a plugin command with an infrared alternative (irKeyCode, irWhen) goes out as IR while the
# device's config switch is on
python3 "$SCRIPT_DIR/test_plugin_ir_commands.py"
python3 "$SCRIPT_DIR/test_plugin_device_save.py"
python3 "$SCRIPT_DIR/test_plugin_pair_listen.py"
python3 "$SCRIPT_DIR/test_plugin_hub_name.py"
python3 "$SCRIPT_DIR/test_plugin_datagrams.py"
# the setup page of a plugin and the calls it makes
python3 "$SCRIPT_DIR/test_plugin_setup.py"
# sliders and selects of a plugin device: what the plugin receives, what is refused, what a save keeps
python3 "$SCRIPT_DIR/test_plugin_controls.py"
# the events a manifest names reach the plugin (command_sent, device_state, activity_state, config_changed), the links between devices
python3 "$SCRIPT_DIR/test_plugin_events.py"
# their sender: the longest event, a burst to a plugin that reads, one that does not read
build_test -Wall -Wextra -O1 -g -fsanitize=address,undefined -I"$REPO_ROOT/payload/source" -DHARMONY_PLUGINS_RUN_DIR="\"${PLUGIN_TEST_RUN}e\"" -o "$BUILD_DIR/test_plugin_events" "$SCRIPT_DIR/test_plugin_events.c" "$REPO_ROOT"/payload/source/{plugin_events,cJSON}.c -lpthread -lm && "$BUILD_DIR/test_plugin_events"
# who is told of a plugin's reply: once, also without a reply, with its slot taken, taken back or at the shutdown
build_test -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -I"$REPO_ROOT/payload/source" -DHARMONY_PLUGINS_RUN_DIR="\"$PLUGIN_TEST_RUN\"" -DPLUGIN_IPC_REPLY_MAX_MS=100 -o "$BUILD_DIR/test_plugin_reply" "$SCRIPT_DIR/test_plugin_reply.c" "$REPO_ROOT"/payload/source/{plugin_ipc,cJSON}.c -lpthread -lm && "$BUILD_DIR/test_plugin_reply"
