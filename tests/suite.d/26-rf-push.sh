# C unit tests of what hub_rf pushes to a remote, and mDNS and SSDP packets
# (split from 26-unit-tests-b.sh; the suite sources this file)

# Remote: windowed OTA data frames that arrive outside OTA mode (real RF receive thread)
build_test -Wall -O2 -I"$REPO_ROOT/payload/source" -I"$REPO_ROOT/payload/source/remote" -o "$BUILD_DIR/test_remote_stray_ota_data" "$SCRIPT_DIR/test_remote_stray_ota_data.c" \
    "$REPO_ROOT"/payload/source/remote/{remote_config,remote_fb,remote_i18n,remote_input,remote_picture,remote_power,remote_battery,remote_flightlog,remote_present,remote_rf,remote_rf_ota,remote_rf_sync,remote_ha,remote_ir,remote_blob,remote_ir_tx,remote_ir_rx,remote_ir_codec,remote_ui_ir_learn,remote_state,remote_ui,remote_ui_activities,remote_ui_devices,remote_ui_numpad,remote_ui_favorites,remote_ui_gestures,remote_ui_pairing,remote_ui_menu,remote_ui_help,remote_ui_sleep,remote_ui_now_playing,remote_ui_steps,remote_ui_fixes,remote_ui_activity,remote_link,remote_ui_settings,remote_ui_settings_actions,remote_theme,remote_ui_scroll,remote_transition,remote_nav,remote_plugin,remote_plugin_app,remote_plugin_view,../remote_plugin_pkg}.c \
    "$REPO_ROOT"/payload/source/{remote_stock_icons,cJSON,sha256,timezone_db}.c -lpthread -lm && \
    HARMONY_MOCK_DIR="/tmp/harmony_mock" LD_PRELOAD="$BUILD_DIR/libmock_hardware.so" "$BUILD_DIR/test_remote_stray_ota_data"
build_test -Wall -Wextra -O2 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_mdns_packet" "$SCRIPT_DIR/test_mdns_packet.c" "$REPO_ROOT/payload/source/hub_mdns.c" "$REPO_ROOT/payload/source/cJSON.c" -lm && "$BUILD_DIR/test_mdns_packet"
build_test -Wall -Wextra -O2 -Wl,--wrap=clock_gettime -Wl,--wrap=bind -Wl,--wrap=setsockopt -Wl,--wrap=sendto -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_ssdp_address" \
    "$SCRIPT_DIR/test_ssdp_address.c" "$REPO_ROOT"/payload/source/{hub_ssdp,ws_server}.c -lpthread && "$BUILD_DIR/test_ssdp_address"
# hub_rf config push targets (all hub_rf sources as build/compile_all.sh lists them, main renamed; /dev/rfspi is a socket pair)
build_test -Wall -O2 -fsanitize=address -include sys/stat.h -include time.h -Dmain=hub_rf_main -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_rf_push_targets" "$SCRIPT_DIR/test_rf_push_targets.c" \
    $(sed -n 's/^ *RF_SRCS="\(.*\)"$/\1/p' "$REPO_ROOT/build/compile_all.sh" | sed "s|payload/|$REPO_ROOT/payload/|g") "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm
ASAN_PRELOAD=$(ldd "$BUILD_DIR/test_rf_push_targets" 2>/dev/null | grep libasan | awk '{print $3}' || true)
HARMONY_MOCK_DIR="/tmp/harmony_mock" LD_PRELOAD="${ASAN_PRELOAD:+$ASAN_PRELOAD:}$BUILD_DIR/libmock_hardware.so" "$BUILD_DIR/test_rf_push_targets"
# hub_rf config push step list: device warmup step, leading delay step, default steps (own mock folder)
build_test -Wall -O2 -fsanitize=address -include sys/stat.h -include time.h -Dmain=hub_rf_main -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_rf_push_steps" "$SCRIPT_DIR/test_rf_push_steps.c" \
    $(sed -n 's/^ *RF_SRCS="\(.*\)"$/\1/p' "$REPO_ROOT/build/compile_all.sh" | sed "s|payload/|$REPO_ROOT/payload/|g") "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm
PUSH_STEPS_DIR="$(mktemp -d /tmp/hng_push_steps.XXXXXX)"
mkdir -p "$PUSH_STEPS_DIR/data/harmony/config"
HARMONY_MOCK_DIR="$PUSH_STEPS_DIR" LD_PRELOAD="${ASAN_PRELOAD:+$ASAN_PRELOAD:}$BUILD_DIR/libmock_hardware.so" "$BUILD_DIR/test_rf_push_steps" \
    || { rm -rf "$PUSH_STEPS_DIR"; exit 1; }
rm -rf "$PUSH_STEPS_DIR"
# hub_rf navigation keys: RF_MSG_ACT_FLAGS keys, SETTINGS_PUSH mode, legacy backup and RF API (own mock folder)
build_test -Wall -O2 -include sys/stat.h -include time.h -Dmain=hub_rf_main -DRF_API_PORT=9197 -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_rf_nav_keys_push" "$SCRIPT_DIR/test_rf_nav_keys_push.c" \
    $(sed -n 's/^ *RF_SRCS="\(.*\)"$/\1/p' "$REPO_ROOT/build/compile_all.sh" | sed "s|payload/|$REPO_ROOT/payload/|g") "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm
NAV_PUSH_DIR="$(mktemp -d /tmp/hng_nav_push.XXXXXX)"
mkdir -p "$NAV_PUSH_DIR/data/harmony/config"
HARMONY_MOCK_DIR="$NAV_PUSH_DIR" LD_PRELOAD="$BUILD_DIR/libmock_hardware.so" "$BUILD_DIR/test_rf_nav_keys_push" \
    || { rm -rf "$NAV_PUSH_DIR"; exit 1; }
rm -rf "$NAV_PUSH_DIR"
# hub_rf config push: the icons of on-screen buttons, only for remotes that report RF_CAP_BUTTON_ICONS (own mock folder)
build_test -Wall -O2 -fsanitize=address -include sys/stat.h -include time.h -Dmain=hub_rf_main -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_rf_push_button_icons" "$SCRIPT_DIR/test_rf_push_button_icons.c" \
    $(sed -n 's/^ *RF_SRCS="\(.*\)"$/\1/p' "$REPO_ROOT/build/compile_all.sh" | sed "s|payload/|$REPO_ROOT/payload/|g") "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm
PUSH_ICONS_DIR="$(mktemp -d /tmp/hng_push_icons.XXXXXX)"
mkdir -p "$PUSH_ICONS_DIR/data/harmony/config"
HARMONY_MOCK_DIR="$PUSH_ICONS_DIR" LD_PRELOAD="${ASAN_PRELOAD:+$ASAN_PRELOAD:}$BUILD_DIR/libmock_hardware.so" "$BUILD_DIR/test_rf_push_button_icons" \
    || { rm -rf "$PUSH_ICONS_DIR"; exit 1; }
rm -rf "$PUSH_ICONS_DIR"
# hub_rf config push: RF_CAP_ACT_UI_OPTS / RF_CAP_BUTTON_LAYOUT frames, 26 devices to a new and an older remote (own mock folder)
build_test -Wall -O2 -fsanitize=address -include sys/stat.h -include time.h -Dmain=hub_rf_main -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_rf_push_ui_opts" "$SCRIPT_DIR/test_rf_push_ui_opts.c" \
    $(sed -n 's/^ *RF_SRCS="\(.*\)"$/\1/p' "$REPO_ROOT/build/compile_all.sh" | sed "s|payload/|$REPO_ROOT/payload/|g") "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm
PUSH_UI_DIR="$(mktemp -d /tmp/hng_push_ui.XXXXXX)"
mkdir -p "$PUSH_UI_DIR/data/harmony/config"
HARMONY_MOCK_DIR="$PUSH_UI_DIR" LD_PRELOAD="${ASAN_PRELOAD:+$ASAN_PRELOAD:}$BUILD_DIR/libmock_hardware.so" "$BUILD_DIR/test_rf_push_ui_opts" \
    || { rm -rf "$PUSH_UI_DIR"; exit 1; }
rm -rf "$PUSH_UI_DIR"
# hub_rf config push: a remote's own device order and an activity's (deviceOrder in the slot map), new and older remote (own mock folder)
build_test -Wall -O2 -fsanitize=address -include sys/stat.h -include time.h -Dmain=hub_rf_main -Wl,--wrap=pthread_create -Wl,--wrap=rf_send_frame_acked -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_rf_push_device_scopes" "$SCRIPT_DIR/test_rf_push_device_scopes.c" \
    $(sed -n 's/^ *RF_SRCS="\(.*\)"$/\1/p' "$REPO_ROOT/build/compile_all.sh" | sed "s|payload/|$REPO_ROOT/payload/|g") "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm
PUSH_ORDER_DIR="$(mktemp -d /tmp/hng_push_order.XXXXXX)"
mkdir -p "$PUSH_ORDER_DIR/data/harmony/config"
HARMONY_MOCK_DIR="$PUSH_ORDER_DIR" LD_PRELOAD="${ASAN_PRELOAD:+$ASAN_PRELOAD:}$BUILD_DIR/libmock_hardware.so" "$BUILD_DIR/test_rf_push_device_scopes" \
    || { rm -rf "$PUSH_ORDER_DIR"; exit 1; }
rm -rf "$PUSH_ORDER_DIR"
# hub_rf config push: device-page icons and flags (RF_MSG_DEVICE_CMD_ICONS) to a remote with RF_CAP9_DEVICE_ICONS only,
# the command icon an activity button without its own takes, and caps9 of the version report (#741)
build_test -Wall -O2 -fsanitize=address -include sys/stat.h -include time.h -Dmain=hub_rf_main -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_rf_push_device_icons" "$SCRIPT_DIR/test_rf_push_device_icons.c" \
    $(sed -n 's/^ *RF_SRCS="\(.*\)"$/\1/p' "$REPO_ROOT/build/compile_all.sh" | sed "s|payload/|$REPO_ROOT/payload/|g") "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm
PUSH_ICONS_DIR="$(mktemp -d /tmp/hng_push_icons.XXXXXX)"
mkdir -p "$PUSH_ICONS_DIR/data/harmony/config"
HARMONY_MOCK_DIR="$PUSH_ICONS_DIR" LD_PRELOAD="${ASAN_PRELOAD:+$ASAN_PRELOAD:}$BUILD_DIR/libmock_hardware.so" "$BUILD_DIR/test_rf_push_device_icons" \
    || { rm -rf "$PUSH_ICONS_DIR"; exit 1; }
rm -rf "$PUSH_ICONS_DIR"

# hub_rf: Home Assistant devices to a remote with RF_CAP_HA_DEVICES, the 255 text frame budget, RF_MSG_HA_VALUE (own mock folder)
build_test -Wall -O2 -fsanitize=address -include sys/stat.h -include time.h -Dmain=hub_rf_main -Wl,--wrap=enqueue_remote_device_cmd_slot -Wl,--wrap=http_request_local -Wl,--wrap=custom_icon_registry_sync_remote -Wl,--wrap=custom_icon_registry_has_uploaded_file -Wl,--wrap=rf_plugin_busy -Wl,--wrap=rf_blob_busy -Wl,--wrap=pthread_create -Wl,--wrap=rf_send_frame_acked -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_rf_push_ha" "$SCRIPT_DIR/test_rf_push_ha.c" \
    $(sed -n 's/^ *RF_SRCS="\(.*\)"$/\1/p' "$REPO_ROOT/build/compile_all.sh" | sed "s|payload/|$REPO_ROOT/payload/|g") "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm
PUSH_HA_DIR="$(mktemp -d /tmp/hng_push_ha.XXXXXX)"
mkdir -p "$PUSH_HA_DIR/data/harmony/config" "$PUSH_HA_DIR/data/harmony/plugins/ac"
HARMONY_MOCK_DIR="$PUSH_HA_DIR" LD_PRELOAD="${ASAN_PRELOAD:+$ASAN_PRELOAD:}$BUILD_DIR/libmock_hardware.so" "$BUILD_DIR/test_rf_push_ha" \
    || { rm -rf "$PUSH_HA_DIR"; exit 1; }
rm -rf "$PUSH_HA_DIR"
# hub_rf switch start notice only to remotes that report RF_CAP_SWITCH_START
build_test -Wall -O2 -fsanitize=address -include sys/stat.h -include time.h -Dmain=hub_rf_main -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_rf_switch_notice" "$SCRIPT_DIR/test_rf_switch_notice.c" \
    $(sed -n 's/^ *RF_SRCS="\(.*\)"$/\1/p' "$REPO_ROOT/build/compile_all.sh" | sed "s|payload/|$REPO_ROOT/payload/|g") "$REPO_ROOT/payload/source/cJSON.c" -Wl,--wrap=usleep -lpthread -lm
HARMONY_MOCK_DIR="/tmp/harmony_mock" HARMONY_MOCK_ACTIVITY_FILES=1 LD_PRELOAD="${ASAN_PRELOAD:+$ASAN_PRELOAD:}$BUILD_DIR/libmock_hardware.so" "$BUILD_DIR/test_rf_switch_notice"
# UTF-8 label fragments, capability gating and language settings on the real Hub push path.
build_test -Wall -O2 -fsanitize=address -include sys/stat.h -include time.h -Dmain=hub_rf_main -I"$REPO_ROOT/payload/source" -o "$BUILD_DIR/test_rf_push_hebrew_labels" "$SCRIPT_DIR/test_rf_push_hebrew_labels.c" \
    $(sed -n 's/^ *RF_SRCS="\(.*\)"$/\1/p' "$REPO_ROOT/build/compile_all.sh" | sed "s|payload/|$REPO_ROOT/payload/|g") "$REPO_ROOT/payload/source/cJSON.c" -lpthread -lm
PUSH_HEBREW_DIR="$(mktemp -d /tmp/hng_push_hebrew.XXXXXX)"
mkdir -p "$PUSH_HEBREW_DIR/data/harmony/config"
HARMONY_MOCK_DIR="$PUSH_HEBREW_DIR" LD_PRELOAD="${ASAN_PRELOAD:+$ASAN_PRELOAD:}$BUILD_DIR/libmock_hardware.so" "$BUILD_DIR/test_rf_push_hebrew_labels" \
    || { rm -rf "$PUSH_HEBREW_DIR"; exit 1; }
rm -rf "$PUSH_HEBREW_DIR"
