# C unit tests of key and command dispatch, the orchestrator (traces, transitions, threads), logs and small parsers
# (split from 26-unit-tests-b.sh; the suite sources this file)

build_test -Wall -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_rf_companion_timeout" "$SCRIPT_DIR/test_rf_companion_timeout.c" "$REPO_ROOT/payload/source/rf_keymap.c" "$REPO_ROOT/payload/source/rf_plugin_controls.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_rf_companion_timeout"
build_test -Wall -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_rf_cmd_label_match" "$SCRIPT_DIR/test_rf_cmd_label_match.c" "$REPO_ROOT/payload/source/rf_keymap.c" "$REPO_ROOT/payload/source/rf_plugin_controls.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_rf_cmd_label_match"
# A companion key press is never seen half stored (strncpy wrapped to widen the window)
build_test -Wall -O2 -fno-builtin-strncpy -Wl,--wrap=strncpy -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_rf_companion_race" "$SCRIPT_DIR/test_rf_companion_race.c" "$REPO_ROOT/payload/source/rf_keymap.c" "$REPO_ROOT/payload/source/rf_plugin_controls.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_rf_companion_race"
build_test -Wall -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_ir_capture" "$SCRIPT_DIR/test_ir_capture.c" "$REPO_ROOT/payload/source/ir_encoder.c" "$REPO_ROOT/payload/source/ir_i2s.c" -lpthread && "$BUILD_DIR/test_ir_capture" "$SCRIPT_DIR/fixtures/ir/samsung36_volume_up.i2s"
# Remote: an activity change reported right after a wake that follows a suspend
build_test -Wall -O2 -I"$REPO_ROOT/payload/source" -I"$REPO_ROOT/payload/source/remote" -o "$BUILD_DIR/test_remote_wake_catchup" "$SCRIPT_DIR/test_remote_wake_catchup.c" \
    "$REPO_ROOT"/payload/source/remote/{remote_config,remote_fb,remote_i18n,remote_input,remote_picture,remote_power,remote_battery,remote_flightlog,remote_present,remote_rf,remote_rf_ota,remote_rf_sync,remote_ha,remote_ir,remote_blob,remote_ir_tx,remote_ir_rx,remote_ir_codec,remote_ui_ir_learn,remote_state,remote_ui,remote_ui_activities,remote_ui_devices,remote_ui_numpad,remote_ui_favorites,remote_ui_gestures,remote_ui_pairing,remote_ui_menu,remote_ui_help,remote_ui_sleep,remote_ui_now_playing,remote_ui_steps,remote_ui_fixes,remote_ui_activity,remote_link,remote_ui_settings,remote_ui_settings_actions,remote_theme,remote_ui_scroll,remote_transition,remote_nav,remote_plugin,remote_plugin_app,remote_plugin_view,../remote_plugin_pkg}.c \
    "$REPO_ROOT"/payload/source/{remote_stock_icons,cJSON,sha256,timezone_db}.c -lpthread -lm && \
    HARMONY_MOCK_DIR="/tmp/harmony_mock" LD_PRELOAD="$BUILD_DIR/libmock_hardware.so" "$BUILD_DIR/test_remote_wake_catchup"
build_test -Wall -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_action_lifecycle" "$SCRIPT_DIR/test_action_lifecycle.c" "$REPO_ROOT/payload/source/hw_action.c" "$REPO_ROOT/payload/source/bt_route.c" "$REPO_ROOT/payload/source/bt_adapters.c" "$REPO_ROOT/payload/source/device_command.c" "$REPO_ROOT/payload/source/hub_led_ack.c" "$REPO_ROOT/payload/source/bt_ack.c" "$REPO_ROOT/payload/source/plugin_ipc.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_action_lifecycle"
build_test -Wall -O2 -I"$REPO_ROOT/payload/source" -DHARMONY_PLUGINS_RUN_DIR="\"$BUILD_DIR/macro_run\"" -o "$BUILD_DIR/test_hw_macro_and_classes" "$SCRIPT_DIR/test_hw_macro_and_classes.c" "$REPO_ROOT/payload/source/hw_action.c" "$REPO_ROOT/payload/source/bt_route.c" "$REPO_ROOT/payload/source/bt_adapters.c" "$REPO_ROOT/payload/source/device_command.c" "$REPO_ROOT/payload/source/hub_led_ack.c" "$REPO_ROOT/payload/source/bt_ack.c" "$REPO_ROOT/payload/source/hw_macro.c" "$REPO_ROOT/payload/source/hw_hold.c" "$REPO_ROOT/payload/source/config_sanitize.c" "$REPO_ROOT/payload/source/plugin_ipc.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_hw_macro_and_classes"
build_test -Wall -O2 -Wl,--wrap=hw_device_command_send_ref -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_global_sequences" "$SCRIPT_DIR/test_global_sequences.c" "$REPO_ROOT/payload/source/sequence_store.c" "$REPO_ROOT/payload/source/hw_macro.c" "$REPO_ROOT/payload/source/hw_hold.c" "$REPO_ROOT/payload/source/plugin_ipc.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_global_sequences"
python3 "$SCRIPT_DIR/test_global_sequences_api.py"
# A Home Assistant tap or press refused with 503 at the send does not count for the 90 ms duplicate filter (12.4)
build_test -Wall -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_ha_refused_press" "$SCRIPT_DIR/test_ha_refused_press.c" "$REPO_ROOT/payload/source/hw_action.c" "$REPO_ROOT/payload/source/bt_route.c" "$REPO_ROOT/payload/source/bt_adapters.c" "$REPO_ROOT/payload/source/device_command.c" "$REPO_ROOT/payload/source/hub_led_ack.c" "$REPO_ROOT/payload/source/bt_ack.c" "$REPO_ROOT/payload/source/plugin_ipc.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_ha_refused_press"
build_test -Wall -O2 -Wl,--wrap=fopen -Wl,--wrap=http_post_local -Wl,--wrap=get_monotonic_ms -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_rf_keymap_long_double" "$SCRIPT_DIR/test_rf_keymap_long_double.c" "$REPO_ROOT/payload/source/rf_keymap.c" "$REPO_ROOT/payload/source/rf_plugin_controls.c" "$REPO_ROOT/payload/source/rf_button_list.c" "$REPO_ROOT/payload/source/rf_state.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_rf_keymap_long_double"
# GET /api/latency, hub_rf's side: a key event carries ts (the RF read), dts (the hand-over) and kd/kts (long or double press)
build_test -Wall -O2 -Wl,--wrap=fopen -Wl,--wrap=http_post_local -Wl,--wrap=get_monotonic_ms -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_rf_key_latency_fields" "$SCRIPT_DIR/test_rf_key_latency_fields.c" "$REPO_ROOT/payload/source/rf_keymap.c" "$REPO_ROOT/payload/source/rf_plugin_controls.c" "$REPO_ROOT/payload/source/rf_button_list.c" "$REPO_ROOT/payload/source/rf_state.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_rf_key_latency_fields"
# GET /api/latency, the statistics: phases, groups, p50/p95 over the window, reset
build_test -Wall -Wextra -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_key_latency" "$SCRIPT_DIR/test_key_latency.c" "$REPO_ROOT/payload/source/key_latency.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_key_latency"
# what hub_rf sends for a Home Assistant command (12.4): slot, origin and fixed values, key channel and fallback
build_test -Wall -O2 -Wl,--wrap=fopen -Wl,--wrap=http_post_local -Wl,--wrap=get_monotonic_ms -I"$REPO_ROOT/payload/source" -DHUB_KEY_MAX_DGRAM=400 -o "$BUILD_DIR/test_rf_ha_values" "$SCRIPT_DIR/test_rf_ha_values.c" "$REPO_ROOT/payload/source/rf_keymap.c" "$REPO_ROOT/payload/source/rf_plugin_controls.c" "$REPO_ROOT/payload/source/rf_button_list.c" "$REPO_ROOT/payload/source/rf_state.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_rf_ha_values"
build_test -Wall -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_orch_current_activity" "$SCRIPT_DIR/test_orch_current_activity.c" "$REPO_ROOT/payload/source/hw_hold.c" "$REPO_ROOT/payload/source/bt_route.c" "$REPO_ROOT/payload/source/bt_adapters.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_orch_current_activity"
# Keys held by sequence steps: one per device, a cancel releases them all (orchestrator.c)
build_test -Wall -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_orch_holds" "$SCRIPT_DIR/test_orch_holds.c" "$REPO_ROOT/payload/source/hw_hold.c" "$REPO_ROOT/payload/source/bt_route.c" "$REPO_ROOT/payload/source/bt_adapters.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_orch_holds"
# What the orchestrator sends and when, on a simulated clock, against the recorded traces of
# tests/fixtures/orch_trace (orchestrator.c, orchestrator_queue.c)
mkdir -p "$BUILD_DIR/orch_trace/data"
build_test -Wall -O2 -Wl,--wrap=clock_gettime -Wl,--wrap=sendto -Wl,--wrap=run_bt_saved_script -Wl,--wrap=rename -Wl,--wrap=unlink -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_orch_trace" "$SCRIPT_DIR/test_orch_trace.c" "$REPO_ROOT"/payload/source/{orchestrator,orchestrator_queue,hw_hold,hw_macro,config_store,harmony_limits,config_sanitize,timezone_db,bt_route,bt_adapters,cJSON}.c -lpthread -lm
HARMONY_MOCK_DIR="$BUILD_DIR/orch_trace" LD_PRELOAD="$BUILD_DIR/libmock_hardware.so" "$BUILD_DIR/test_orch_trace" "$SCRIPT_DIR/fixtures/orch_trace"
# The If steps of a sequence: conditions, waits, both branches and tracks, takeover, Help, the dry run (the same sources)
mkdir -p "$BUILD_DIR/orch_if/data"
build_test -Wall -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Wl,--wrap=clock_gettime -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_orch_if" "$SCRIPT_DIR/test_orch_if.c" "$REPO_ROOT"/payload/source/{orchestrator,orchestrator_queue,hw_hold,hw_macro,config_store,harmony_limits,config_sanitize,timezone_db,bt_route,bt_adapters,cJSON}.c -lpthread -lm
ASAN_PRELOAD=$(ldd "$BUILD_DIR/test_orch_if" 2>/dev/null | grep libasan | awk '{print $3}' || true)
HARMONY_MOCK_DIR="$BUILD_DIR/orch_if" LD_PRELOAD="${ASAN_PRELOAD:+$ASAN_PRELOAD:}$BUILD_DIR/libmock_hardware.so" "$BUILD_DIR/test_orch_if"
# Activity transitions: the order and timing of the steps on both tracks, requests during a transition, Help, cancel, restart, power off while off (orchestrator.c)
# (its memcpy() is the Hub's: gcc calls it for a copied struct on x86 only when told to)
STRUCT_MEMCPY=""
gcc -mmemcpy-strategy=libcall:-1:noalign -xc -c /dev/null -o /dev/null 2>/dev/null && STRUCT_MEMCPY=-mmemcpy-strategy=libcall:-1:noalign
build_test -Wall -O2 $STRUCT_MEMCPY -Wl,--wrap=clock_gettime -Wl,--wrap=memcpy -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_orch_machine" "$SCRIPT_DIR/test_orch_machine.c" "$REPO_ROOT/payload/source/hw_hold.c" "$REPO_ROOT/payload/source/bt_route.c" "$REPO_ROOT/payload/source/bt_adapters.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_orch_machine"
# A power off while off (#534): the discrete power offs it sends again (orchestrator_queue.c)
build_test -Wall -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_orch_off_resend" "$SCRIPT_DIR/test_orch_off_resend.c" "$REPO_ROOT/payload/source/cJSON.c" -lm && "$BUILD_DIR/test_orch_off_resend"
# A transition that takes over from another one, from a waiting tail or from a device-power job: the plan is built from the devices that are on (orchestrator.c with the real orchestrator_queue.c)
build_test -Wall -O2 -Wl,--wrap=clock_gettime -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_orch_takeover" "$SCRIPT_DIR/test_orch_takeover.c" "$REPO_ROOT/payload/source/hw_hold.c" "$REPO_ROOT/payload/source/bt_route.c" "$REPO_ROOT/payload/source/bt_adapters.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_orch_takeover"
# The same with the discrete commands left out too when the state shows their result (orchestrator_queue.c)
build_test -Wall -O2 -DORCH_SKIP_DISCRETE=1 -Wl,--wrap=clock_gettime -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_orch_takeover_skip" "$SCRIPT_DIR/test_orch_takeover.c" "$REPO_ROOT/payload/source/hw_hold.c" "$REPO_ROOT/payload/source/bt_route.c" "$REPO_ROOT/payload/source/bt_adapters.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_orch_takeover_skip"
# The activity machine's states, one move at a time: the main track's None, Due and Timed, the tail track's Anchor, Timed, Due and Sent (orchestrator.c)
build_test -Wall -O2 -Wl,--wrap=clock_gettime -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_orch_states" "$SCRIPT_DIR/test_orch_states.c" "$REPO_ROOT/payload/source/hw_hold.c" "$REPO_ROOT/payload/source/bt_route.c" "$REPO_ROOT/payload/source/bt_adapters.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_orch_states"
# The machine on its own thread: requests, cancels and the shutdown while a command goes out, four threads at once; also under ThreadSanitizer (ASLR off, as tests/suite.d/17-ha-bridge.sh)
build_test -Wall -O2 -Wl,--wrap=clock_gettime -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_orch_thread" "$SCRIPT_DIR/test_orch_thread.c" "$REPO_ROOT/payload/source/hw_hold.c" "$REPO_ROOT/payload/source/bt_route.c" "$REPO_ROOT/payload/source/bt_adapters.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_orch_thread"
if command -v setarch >/dev/null 2>&1 && setarch "$(uname -m)" -R true 2>/dev/null; then
    build_test -Wall -O1 -g -fsanitize=thread -Wl,--wrap=clock_gettime -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_orch_thread_tsan" "$SCRIPT_DIR/test_orch_thread.c" "$REPO_ROOT/payload/source/hw_hold.c" "$REPO_ROOT/payload/source/bt_route.c" "$REPO_ROOT/payload/source/bt_adapters.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && \
        TSAN_OPTIONS=halt_on_error=1 setarch "$(uname -m)" -R "$BUILD_DIR/test_orch_thread_tsan"
else
    echo "[*] SKIP: test_orch_thread under TSan (setarch -R not available)"
fi
# The step contract: waiting for an acknowledgement, the second send, the question, a failed transition, with a transport on another thread (orchestrator.c); also under ThreadSanitizer
build_test -Wall -O2 -Wl,--wrap=clock_gettime -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_orch_contract" "$SCRIPT_DIR/test_orch_contract.c" "$REPO_ROOT/payload/source/hw_hold.c" "$REPO_ROOT/payload/source/bt_route.c" "$REPO_ROOT/payload/source/bt_adapters.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && "$BUILD_DIR/test_orch_contract"
if command -v setarch >/dev/null 2>&1 && setarch "$(uname -m)" -R true 2>/dev/null; then
    build_test -Wall -O1 -g -fsanitize=thread -Wl,--wrap=clock_gettime -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_orch_contract_tsan" "$SCRIPT_DIR/test_orch_contract.c" "$REPO_ROOT/payload/source/hw_hold.c" "$REPO_ROOT/payload/source/bt_route.c" "$REPO_ROOT/payload/source/bt_adapters.c" "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm && \
        TSAN_OPTIONS=halt_on_error=1 setarch "$(uname -m)" -R "$BUILD_DIR/test_orch_contract_tsan"
else
    echo "[*] SKIP: test_orch_contract under TSan (setarch -R not available)"
fi
# A timed hold (hw_hold.c): press, a hold every 300 ms, release; the same for MQTT, sequence steps and Test Live
build_test -Wall -Wextra -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_hw_hold" "$SCRIPT_DIR/test_hw_hold.c" "$REPO_ROOT/payload/source/hw_hold.c" && "$BUILD_DIR/test_hw_hold"
# Hub init.sh log cap in a host sandbox (every log in /tmp is capped)
python3 "$SCRIPT_DIR/test_init_log_cap.py"
# hub_sup, the supervisor in place of the loop in init.sh, and rc.sh keeping it
python3 "$SCRIPT_DIR/test_hub_sup.py"
# Log levels (hub_log.h): which lines each level prints, the level file and the debug flag
build_test -Wall -Wextra -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_hub_log" "$SCRIPT_DIR/test_hub_log.c" && "$BUILD_DIR/test_hub_log"
# The log_level action of POST /system: values, names, refusals, the saved file
python3 "$SCRIPT_DIR/test_log_levels_api.py"
python3 "$SCRIPT_DIR/test_init_bt_reattach.py"
build_test -Wall -Wextra -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_bt_state_migrate" "$SCRIPT_DIR/test_bt_state_migrate.c" "$REPO_ROOT/payload/source/bt_migrate.c" "$REPO_ROOT/payload/source/cJSON.c" -lm && "$BUILD_DIR/test_bt_state_migrate"
# hub_daemon's start: a remote map or layout over REMOTE_MAP_FILE_MAX that fits compact is rewritten compact
build_test -Wall -Wextra -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_remote_map_compact" "$SCRIPT_DIR/test_remote_map_compact.c" "$REPO_ROOT/payload/source/remote_map_compact.c" "$REPO_ROOT/payload/source/cJSON.c" -lm && "$BUILD_DIR/test_remote_map_compact"
build_test -Wall -Wextra -O2 -I"$REPO_ROOT/payload/source/hub_btstack" -o "$BUILD_DIR/test_bt_hid_hex" "$SCRIPT_DIR/test_bt_hid_hex.c" && "$BUILD_DIR/test_bt_hid_hex"
build_test -Wall -Wextra -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_mfg" "$SCRIPT_DIR/test_mfg.c" "$REPO_ROOT/payload/source/mfg_id.c" && "$BUILD_DIR/test_mfg"
build_test -Wall -Wextra -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_ws_read_frame" "$SCRIPT_DIR/test_ws_read_frame.c" "$REPO_ROOT/payload/source/ws_server.c" -lpthread && "$BUILD_DIR/test_ws_read_frame"
