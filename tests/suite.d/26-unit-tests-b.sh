# C unit tests of hub_rf frames, configuration trees, remote OTA, IR receiver, Bluetooth queues and key timing
# (moved from tests/run_mock_suite.sh; the suite sources this file)

build_test -Wall -Wextra -O2 -pthread -Wl,--wrap=clock_gettime -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_mqtt_client_io" "$SCRIPT_DIR/test_mqtt_client_io.c" "$REPO_ROOT/payload/source/mqtt_client.c" && "$BUILD_DIR/test_mqtt_client_io"
python3 "$SCRIPT_DIR/test_switched_marker.py"
build_test -Wall -Wextra -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_hbus_config" "$SCRIPT_DIR/test_hbus_config.c" "$REPO_ROOT/payload/source/hbus_config.c" "$REPO_ROOT/payload/source/harmony_limits.c" "$REPO_ROOT/payload/source/sha256.c" "$REPO_ROOT/payload/source/cJSON.c" -lm && "$BUILD_DIR/test_hbus_config" "$SCRIPT_DIR/fixtures/ha/sample_config"
# Configuration trees shared by readers: a save never frees a tree a reader still holds (AddressSanitizer + LeakSanitizer)
build_test -Wall -Wextra -O1 -g -fsanitize=address -pthread -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_config_snap" "$SCRIPT_DIR/test_config_snap.c" "$REPO_ROOT/payload/source/cJSON.c" -lm && "$BUILD_DIR/test_config_snap"
# Key presses read the shared device list without copying it
build_test -Wall -O1 -g -fsanitize=address -pthread -DNET_NO_TLS -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_config_keypath" "$SCRIPT_DIR/test_config_keypath.c" \
    "$REPO_ROOT"/payload/source/{config_store,harmony_limits,resource_cache,hw_action,device_command,hub_led_ack,bt_ack,bt_route,bt_adapters,bt_migrate,config_sanitize,plugin_mgr,plugin_ipc,http_util,sha256,ota_verify,tweetnacl,cJSON,net_action,tls_client,http_client}.c -lm
ASAN_PRELOAD=$(ldd "$BUILD_DIR/test_config_keypath" 2>/dev/null | grep libasan | awk '{print $3}' || true)
LD_PRELOAD="${ASAN_PRELOAD:+$ASAN_PRELOAD:}$BUILD_DIR/libmock_hardware.so" "$BUILD_DIR/test_config_keypath"
build_test -Wall -Wextra -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_hub_events" "$SCRIPT_DIR/test_hub_events.c" "$REPO_ROOT/payload/source/hub_events.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_hub_events"
# Activity sleep timer: range, events, warning, expiry power off, cancel on an activity change (issue #338)
build_test -Wall -Wextra -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_sleep_timer" "$SCRIPT_DIR/test_sleep_timer.c" "$REPO_ROOT/payload/source/sleep_timer.c" "$REPO_ROOT/payload/source/hub_events.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_sleep_timer"
# and its WebSocket actions get_sleep_timer and sleep_timer on the daemon: acks, events, roles (port 9655)
python3 "$SCRIPT_DIR/test_sleep_timer_ws.py"
# hub_rf frame handler on a DEVICE_CMD_REQUEST with no screen button (all hub_rf sources as build/compile_all.sh lists them, main renamed)
build_test -Wall -O2 -fsanitize=address -include sys/stat.h -include time.h -Dmain=hub_rf_main -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_rf_device_cmd_frame" "$SCRIPT_DIR/test_rf_device_cmd_frame.c" \
    $(sed -n 's/^ *RF_SRCS="\(.*\)"$/\1/p' "$REPO_ROOT/build/compile_all.sh" | sed "s|payload/|$REPO_ROOT/payload/|g") "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm
ASAN_PRELOAD=$(ldd "$BUILD_DIR/test_rf_device_cmd_frame" 2>/dev/null | grep libasan | awk '{print $3}' || true)
HARMONY_MOCK_DIR="/tmp/harmony_mock" LD_PRELOAD="${ASAN_PRELOAD:+$ASAN_PRELOAD:}$BUILD_DIR/libmock_hardware.so" "$BUILD_DIR/test_rf_device_cmd_frame"
build_test -Wall -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_rf_status_json" "$SCRIPT_DIR/test_rf_status_json.c" "$REPO_ROOT/payload/source/rf_state.c" "$REPO_ROOT/payload/source/rf_api.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_rf_status_json"
# hub_rf: key frames lost between the remote and the Hub, counted from the key event counter (all hub_rf sources as build/compile_all.sh lists them, main renamed)
build_test -Wall -O2 -include sys/stat.h -include time.h -Dmain=hub_rf_main -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_rf_key_counter" "$SCRIPT_DIR/test_rf_key_counter.c" \
    $(sed -n 's/^ *RF_SRCS="\(.*\)"$/\1/p' "$REPO_ROOT/build/compile_all.sh" | sed "s|payload/|$REPO_ROOT/payload/|g") "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && \
    HARMONY_MOCK_DIR="/tmp/harmony_mock" LD_PRELOAD="$BUILD_DIR/libmock_hardware.so" "$BUILD_DIR/test_rf_key_counter"
build_test -Wall -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_rf_model" "$SCRIPT_DIR/test_rf_model.c" "$REPO_ROOT/payload/source/rf_state.c" "$REPO_ROOT/payload/source/rf_api.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_rf_model"
build_test -Wall -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_rf_battery" "$SCRIPT_DIR/test_rf_battery.c" "$REPO_ROOT/payload/source/rf_state.c" "$REPO_ROOT/payload/source/rf_api.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_rf_battery"
# Remote: home selection and pending confirmation across a config push that rebuilds the list
build_test -Wall -O2 -I"$REPO_ROOT/payload/source" -I"$REPO_ROOT/payload/source/remote" -o "$BUILD_DIR/test_remote_selection_rebuild" "$SCRIPT_DIR/test_remote_selection_rebuild.c" \
    "$REPO_ROOT"/payload/source/remote/{remote_config,remote_fb,remote_i18n,remote_input,remote_picture,remote_power,remote_battery,remote_flightlog,remote_present,remote_rf,remote_rf_ota,remote_rf_sync,remote_ha,remote_ir,remote_blob,remote_ir_tx,remote_ir_rx,remote_ir_codec,remote_ui_ir_learn,remote_state,remote_ui,remote_ui_activities,remote_ui_devices,remote_ui_numpad,remote_ui_favorites,remote_ui_gestures,remote_ui_pairing,remote_ui_menu,remote_ui_help,remote_ui_sleep,remote_ui_now_playing,remote_ui_steps,remote_ui_fixes,remote_ui_activity,remote_link,remote_ui_settings,remote_ui_settings_actions,remote_theme,remote_ui_scroll,remote_transition,remote_nav,remote_plugin,remote_plugin_app,remote_plugin_view,../remote_plugin_pkg}.c \
    "$REPO_ROOT"/payload/source/{remote_stock_icons,cJSON,sha256,timezone_db}.c -lpthread -lm && \
    HARMONY_MOCK_DIR="/tmp/harmony_mock" LD_PRELOAD="$BUILD_DIR/libmock_hardware.so" "$BUILD_DIR/test_remote_selection_rebuild"
build_test -Wall -O2 -Wl,--wrap=link -Wl,--wrap=execl -I"$REPO_ROOT/payload/source" -I"$REPO_ROOT/payload/source/remote" -o "$BUILD_DIR/test_rf_ota_resume" "$SCRIPT_DIR/test_rf_ota_resume.c" "$REPO_ROOT/payload/source/remote/remote_rf_ota.c" "$REPO_ROOT/payload/source/sha256.c" && "$BUILD_DIR/test_rf_ota_resume"
python3 "$SCRIPT_DIR/test_inventory_string_ids.py"
build_test -Wall -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_rf_migrate" "$SCRIPT_DIR/test_rf_migrate.c" "$REPO_ROOT/payload/source/rf_state.c" "$REPO_ROOT/payload/source/rf_api.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_rf_migrate"
build_test -Wall -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_rf_nav_keys" "$SCRIPT_DIR/test_rf_nav_keys.c" "$REPO_ROOT/payload/source/rf_state.c" "$REPO_ROOT/payload/source/rf_api.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_rf_nav_keys"
build_test -Wall -O2 -I"$REPO_ROOT/payload/source" -DOTA_EXTRA_PUBKEY="$(cat "$SCRIPT_DIR/ota_test_pubkey.txt")" -o "$BUILD_DIR/test_rf_ota_lifecycle" "$SCRIPT_DIR/test_rf_ota_lifecycle.c" "$REPO_ROOT/payload/source/rf_state.c" "$REPO_ROOT/payload/source/rf_sync.c" "$REPO_ROOT/payload/source/rf_sleep.c" "$REPO_ROOT/payload/source/rf_receiver.c" "$REPO_ROOT/payload/source/rf_cmdstate.c" "$REPO_ROOT/payload/source/rf_step_state.c" "$REPO_ROOT/payload/source/rf_ota.c" "$REPO_ROOT/payload/source/ota_verify.c" "$REPO_ROOT/payload/source/tweetnacl.c" "$REPO_ROOT/payload/source/sha256.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && HARMONY_MOCK_DIR="/tmp/harmony_mock" LD_PRELOAD="$BUILD_DIR/libmock_hardware.so" "$BUILD_DIR/test_rf_ota_lifecycle"
build_test -Wall -O2 -I"$REPO_ROOT/payload/source" -DOTA_EXTRA_PUBKEY="$(cat "$SCRIPT_DIR/ota_test_pubkey.txt")" -DOTA_EXTRA_CATALOG_PUBKEY="$(cat "$SCRIPT_DIR/ota_test_catalog_pubkey.txt")" -o "$BUILD_DIR/test_ota_verify" "$SCRIPT_DIR/test_ota_verify.c" "$REPO_ROOT/payload/source/ota_verify.c" "$REPO_ROOT/payload/source/tweetnacl.c" "$REPO_ROOT/payload/source/sha256.c" "$REPO_ROOT/payload/source/cJSON.c" -lm && "$BUILD_DIR/test_ota_verify"
# On-demand web UI language packs API (/api/locales): validation, offline upload, signed install
build_test -Wall -Wextra -O2 -DTEST_HARNESS -DNET_NO_TLS -I"$REPO_ROOT/payload/source" -DOTA_EXTRA_PUBKEY="$(cat "$SCRIPT_DIR/ota_test_pubkey.txt")" -o "$BUILD_DIR/test_http_api_locales" "$SCRIPT_DIR/test_http_api_locales.c" "$REPO_ROOT/payload/source/http_api_locales.c" "$REPO_ROOT/payload/source/http_util.c" "$REPO_ROOT/payload/source/ota_verify.c" "$REPO_ROOT/payload/source/tweetnacl.c" "$REPO_ROOT/payload/source/sha256.c" "$REPO_ROOT/payload/source/cJSON.c" -lm && "$BUILD_DIR/test_http_api_locales"
# the same check by the Hub's own hub_util, on a published release (its platform and key: tests/mips.sh)
[ "${SUITE_MIPS:-}" != 1 ] || python3 "$SCRIPT_DIR/test_release_signature.py"
# The remote plugin catalog: the catalog key or a release key signs it, the remote-plugins mark,
# the entries kept, added repositories (unverified, never shadowing an official id, also with the
# official catalog unread), the download
RPC="$BUILD_DIR/rplugin_catalog"
build_test -Wall -O2 -I"$REPO_ROOT/payload/source" -DOTA_EXTRA_PUBKEY="$(cat "$SCRIPT_DIR/ota_test_pubkey.txt")" \
    -DOTA_EXTRA_CATALOG_PUBKEY="$(cat "$SCRIPT_DIR/ota_test_catalog_pubkey.txt")" -DTEST_DIR="\"$RPC\"" \
    -DOTA_EXTRA_DEV_PUBKEY="$(cat "$SCRIPT_DIR/ota_test_dev_pubkey.txt")" \
    -DREMOTE_PLUGIN_REPOS_FILE="\"$RPC/repos.json\"" -DREMOTE_PLUGIN_CATALOG_CACHE="\"$RPC/cache.json\"" -DREMOTE_PLUGIN_OFFICIAL_IDS="\"$RPC/official_ids.json\"" \
    -o "$BUILD_DIR/test_remote_plugin_catalog" "$SCRIPT_DIR/test_remote_plugin_catalog.c" \
    "$REPO_ROOT"/payload/source/{remote_plugin_catalog,remote_plugin_pkg,ota_verify,tweetnacl,sha256,cJSON}.c -lpthread -lm \
    && "$BUILD_DIR/test_remote_plugin_catalog"

# hub_rf: frames from a CC2544 slot that holds no remote (all hub_rf sources as build/compile_all.sh lists them, main renamed)
build_test -Wall -O2 -include sys/stat.h -include time.h -Dmain=hub_rf_main -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_rf_foreign_slot" "$SCRIPT_DIR/test_rf_foreign_slot.c" \
    $(sed -n 's/^ *RF_SRCS="\(.*\)"$/\1/p' "$REPO_ROOT/build/compile_all.sh" | sed "s|payload/|$REPO_ROOT/payload/|g") "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && \
    HARMONY_MOCK_DIR="/tmp/harmony_mock" LD_PRELOAD="$BUILD_DIR/libmock_hardware.so" "$BUILD_DIR/test_rf_foreign_slot"
# 4b. IR receiver: decoding a real recording, and a send while a stalled receiver is closing
build_test -Wall -O2 -pthread -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_ir_rx_decode" "$SCRIPT_DIR/test_ir_rx_decode.c" "$REPO_ROOT/payload/source/ir_i2s.c" && "$BUILD_DIR/test_ir_rx_decode" "$SCRIPT_DIR/fixtures/ir/samsung36_volume_up.i2s"
build_test -Wall -O1 -g -fsanitize=address -pthread -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_ir_blob" "$SCRIPT_DIR/test_ir_blob.c" "$REPO_ROOT/payload/source/ir_i2s.c" && "$BUILD_DIR/test_ir_blob"
# platform.h: the Hub's answers, and a header given with HARMONY_PLATFORM_OVERRIDE replacing them
build_test -Wall -Wextra -O1 -g -fsanitize=address,undefined -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_platform_hub" "$SCRIPT_DIR/test_platform.c" && "$BUILD_DIR/test_platform_hub"
build_test -Wall -Wextra -O1 -g -fsanitize=address,undefined "-DHARMONY_PLATFORM_OVERRIDE=\"$SCRIPT_DIR/fixtures/platform/override.h\"" -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_platform_override" "$SCRIPT_DIR/test_platform.c" && "$BUILD_DIR/test_platform_override"
build_test -Wall -Wextra -O1 -g -fsanitize=address,undefined "-DHARMONY_PLATFORM_OVERRIDE=\"$SCRIPT_DIR/fixtures/platform/override_ota.h\"" -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_platform_override_ota" "$SCRIPT_DIR/test_platform.c" && "$BUILD_DIR/test_platform_override_ota"
build_test -Wall -O2 -pthread -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_ir_tx_stall" "$SCRIPT_DIR/test_ir_tx_stall.c" "$REPO_ROOT/payload/source/ir_i2s.c" && HARMONY_MOCK_DIR="/tmp/harmony_mock" LD_PRELOAD="$BUILD_DIR/libmock_hardware.so" "$BUILD_DIR/test_ir_tx_stall"
build_test -Wall -O2 -pthread -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_ir_capture_mode_race" "$SCRIPT_DIR/test_ir_capture_mode_race.c" "$REPO_ROOT/payload/source/ir_i2s.c" && HARMONY_MOCK_DIR="/tmp/harmony_mock" LD_PRELOAD="$BUILD_DIR/libmock_hardware.so" "$BUILD_DIR/test_ir_capture_mode_race"
# Learning a press through the receiver thread, also while the capture mode is on
build_test -Wall -Wextra -O2 -pthread -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_ir_learn_capture" "$SCRIPT_DIR/test_ir_learn_capture.c" "$REPO_ROOT/payload/source/ir_i2s.c" -lm && HARMONY_MOCK_DIR="/tmp/harmony_mock" LD_PRELOAD="$BUILD_DIR/libmock_hardware.so" "$BUILD_DIR/test_ir_learn_capture"
# ... and a learn result crossing the waiter's limit (it gives up right at the deadline here): no write after it gave up
build_test -Wall -Wextra -O1 -g -fsanitize=address -pthread -DIR_LEARN_GRACE_MS=0 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_ir_learn_capture_race" "$SCRIPT_DIR/test_ir_learn_capture.c" "$REPO_ROOT/payload/source/ir_i2s.c" -lm
ASAN_PRELOAD=$(ldd "$BUILD_DIR/test_ir_learn_capture_race" 2>/dev/null | grep libasan | awk '{print $3}' || true)
HARMONY_MOCK_DIR="/tmp/harmony_mock" ASAN_OPTIONS=detect_leaks=0 LD_PRELOAD="${ASAN_PRELOAD:+$ASAN_PRELOAD:}$BUILD_DIR/libmock_hardware.so" "$BUILD_DIR/test_ir_learn_capture_race" race

# 4c. hub_btstack reconnect queue and connected-hosts file
build_test -Wall -Wextra -O2 -I"$REPO_ROOT/payload/source/hub_btstack" -o "$BUILD_DIR/test_bt_release_timers" "$SCRIPT_DIR/test_bt_release_timers.c" && "$BUILD_DIR/test_bt_release_timers"
build_test -Wall -Wextra -O2 -I"$REPO_ROOT/payload/source/hub_btstack" -o "$BUILD_DIR/test_bt_reconnect_queue" "$SCRIPT_DIR/test_bt_reconnect_queue.c" "$REPO_ROOT/payload/source/hub_btstack/bt_reconnect_queue.c" && "$BUILD_DIR/test_bt_reconnect_queue"
build_test -Wall -Wextra -O2 -I"$REPO_ROOT/payload/source/hub_btstack" -o "$BUILD_DIR/test_bt_le_pair_window" "$SCRIPT_DIR/test_bt_le_pair_window.c" "$REPO_ROOT/payload/source/hub_btstack/bt_le_pair_window.c" && "$BUILD_DIR/test_bt_le_pair_window"
build_test -Wall -Wextra -O2 -I"$REPO_ROOT/payload/source/hub_btstack" -o "$BUILD_DIR/test_bt_hid_queue" "$SCRIPT_DIR/test_bt_hid_queue.c" "$REPO_ROOT/payload/source/hub_btstack/bt_hid_queue.c" && "$BUILD_DIR/test_bt_hid_queue"
# The key pipe: hub_btstack's reader (bt_cmd.c with stubs), and hub_daemon's hand-off in one checked write
build_test -Wall -Wextra -Wno-format-truncation -Wno-stringop-truncation -O2 -I"$REPO_ROOT/payload/source/hub_btstack" -o "$BUILD_DIR/test_bt_key_pipe" "$SCRIPT_DIR/test_bt_key_pipe.c" && "$BUILD_DIR/test_bt_key_pipe"
# Saved Bluetooth scripts (bt_script.c), without hub_btstack
build_test -Wall -Wextra -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_bt_script" "$SCRIPT_DIR/test_bt_script.c" -lpthread && "$BUILD_DIR/test_bt_script"
# The PSKEY files a factory reset keeps (build/kernel6/init.c)
build_test -Wall -Wextra -Wno-format-truncation -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_init_keep_pskeys" "$SCRIPT_DIR/test_init_keep_pskeys.c" "$REPO_ROOT/payload/source/flash_image.c" && "$BUILD_DIR/test_init_keep_pskeys"
build_test -Wall -O2 -I"$REPO_ROOT/payload/source" -Wl,--wrap=open -o "$BUILD_DIR/test_bt_key_handoff" "$SCRIPT_DIR/test_bt_key_handoff.c" "$REPO_ROOT/payload/source/hw_action.c" "$REPO_ROOT/payload/source/bt_route.c" "$REPO_ROOT/payload/source/bt_adapters.c" "$REPO_ROOT/payload/source/device_command.c" "$REPO_ROOT/payload/source/hw_hold.c" "$REPO_ROOT/payload/source/hub_led_ack.c" "$REPO_ROOT/payload/source/bt_ack.c" "$REPO_ROOT/payload/source/plugin_ipc.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_bt_key_handoff"
# hub_rf's key queue: a quick tap keeps its press, a queued key is sent at once, the idle worker sleeps
build_test -Wall -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_rf_key_queue" "$SCRIPT_DIR/test_rf_key_queue.c" "$REPO_ROOT/payload/source/rf_keymap.c" "$REPO_ROOT/payload/source/rf_plugin_controls.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_rf_key_queue"
# hub_daemon: a key from a remote goes out without the gaps between commands (daemon in --dry-run, mock key pipe)
python3 "$SCRIPT_DIR/test_live_key_gaps.py"
# hub_daemon: what clients send waits its gaps on a thread of its own, so nobody else waits with it
python3 "$SCRIPT_DIR/test_client_commands_thread.py"
# Key trace (debug logging): the TS line from hub_daemon, and hub_btstack's line per key
python3 "$SCRIPT_DIR/test_key_trace.py"
build_test -Wall -Wextra -O2 -I"$REPO_ROOT/payload/source/hub_btstack" -o "$BUILD_DIR/test_bt_key_trace" "$SCRIPT_DIR/test_bt_key_trace.c" && "$BUILD_DIR/test_bt_key_trace"
