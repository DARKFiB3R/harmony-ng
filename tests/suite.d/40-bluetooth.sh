# Bluetooth (hub_btstack and the hub_daemon side of it)
# hub_btstack's command lines, host table, kept wake key, releases and files, against a fake BTstack
build_test -Wall -Wextra -Wno-format-truncation -O1 -g -fsanitize=address,undefined -I"$REPO_ROOT/payload/source" -I"$REPO_ROOT/payload/source/hub_btstack" \
    -o "$BUILD_DIR/test_bt_hub_btstack" "$SCRIPT_DIR/test_bt_hub_btstack.c" \
    "$REPO_ROOT/payload/source/hub_btstack/bt_reconnect_queue.c" "$REPO_ROOT/payload/source/hub_btstack/bt_status_json.c" \
    "$REPO_ROOT/payload/source/hub_btstack/bt_le_pair_window.c" "$REPO_ROOT/payload/source/harmony_limits.c" "$REPO_ROOT/payload/source/cJSON.c" -lm \
    && "$BUILD_DIR/test_bt_hub_btstack"
# issue 294: PIN pairing (0000 first, the host's code when refused), the PS3 BD Remote profile
build_test -Wall -Wextra -Wno-format-truncation -O1 -g -fsanitize=address,undefined -I"$REPO_ROOT/payload/source" -I"$REPO_ROOT/payload/source/hub_btstack" \
    -o "$BUILD_DIR/test_bt_ps3_pin" "$SCRIPT_DIR/test_bt_ps3_pin.c" \
    "$REPO_ROOT/payload/source/hub_btstack/bt_reconnect_queue.c" "$REPO_ROOT/payload/source/hub_btstack/bt_status_json.c" \
    "$REPO_ROOT/payload/source/hub_btstack/bt_le_pair_window.c" "$REPO_ROOT/payload/source/harmony_limits.c" "$REPO_ROOT/payload/source/cJSON.c" -lm \
    && "$BUILD_DIR/test_bt_ps3_pin"
# Classic HID remote as a Hub input (bt_classic_input.c) loaded from a remote_definition manifest
build_test -Wall -Wextra -Wno-format-truncation -O1 -g -fsanitize=address,undefined -I"$REPO_ROOT/payload/source" -I"$REPO_ROOT/payload/source/hub_btstack" \
    -o "$BUILD_DIR/test_bt_classic_input" "$SCRIPT_DIR/test_bt_classic_input.c" \
    "$REPO_ROOT/payload/source/hub_btstack/bt_reconnect_queue.c" "$REPO_ROOT/payload/source/hub_btstack/bt_status_json.c" \
    "$REPO_ROOT/payload/source/hub_btstack/bt_le_pair_window.c" "$REPO_ROOT/payload/source/harmony_limits.c" "$REPO_ROOT/payload/source/cJSON.c" -lm \
    && "$BUILD_DIR/test_bt_classic_input"
# roadmap 3.3: hub_btstack answers hub_daemon (ACK / NACK of a request, after the real send) and
# pushes its link events (LINK_UP / LINK_DOWN / LINK_GONE, HELLO); no hub_daemon socket blocks nothing
build_test -Wall -Wextra -Wno-format-truncation -O1 -g -fsanitize=address,undefined -I"$REPO_ROOT/payload/source" -I"$REPO_ROOT/payload/source/hub_btstack" \
    -o "$BUILD_DIR/test_bt_reply" "$SCRIPT_DIR/test_bt_reply.c" \
    "$REPO_ROOT/payload/source/hub_btstack/bt_reconnect_queue.c" "$REPO_ROOT/payload/source/hub_btstack/bt_status_json.c" \
    "$REPO_ROOT/payload/source/hub_btstack/bt_le_pair_window.c" "$REPO_ROOT/payload/source/harmony_limits.c" "$REPO_ROOT/payload/source/cJSON.c" -lm \
    && "$BUILD_DIR/test_bt_reply"
# roadmap 3.3: hub_btstack's real sender and hub_daemon's real reader in one process (the line
# formats of docs/API.md 6.9 agree on both sides)
build_test -Wall -Wextra -O1 -g -fsanitize=address,undefined -pthread -DTEST_HARNESS=1 \
    "-DBT_REPLY_SOCK=\"/tmp/hng_bt_ack_e2e.sock\"" -DREQ_KEPT_MAX_MS=400 -I"$REPO_ROOT/payload/source" -I"$REPO_ROOT/payload/source/hub_btstack" \
    -o "$BUILD_DIR/test_bt_ack_e2e" "$SCRIPT_DIR/test_bt_ack_e2e.c" "$REPO_ROOT/payload/source/bt_ack.c" \
    "$REPO_ROOT/payload/source/hub_btstack/bt_reply.c" && timeout 60 "$BUILD_DIR/test_bt_ack_e2e"
# more than one adapter, one hub_btstack each: an instance's paths, config/bt_adapters.json, routing
# by role and by device, what each instance owns, the hciN it opens
build_test -Wall -Wextra -O1 -g -fsanitize=address,undefined -I"$REPO_ROOT/payload/source" -I"$REPO_ROOT/payload/source/hub_btstack" \
    -o "$BUILD_DIR/test_bt_adapters" "$SCRIPT_DIR/test_bt_adapters.c" "$REPO_ROOT/payload/source/harmony_limits.c" "$REPO_ROOT/payload/source/cJSON.c" \
    "$REPO_ROOT/payload/source/hub_btstack/bt_status_json.c" "$REPO_ROOT/payload/source/hub_btstack/bt_pages.c" -lm \
    && "$BUILD_DIR/test_bt_adapters"
# one hub_btstack per adapter, hub_daemon's side: each instance's HELLO, link events and requests,
# link_sync to each instance's socket, one instance dying while the other goes on
build_test -Wall -Wextra -O1 -g -fsanitize=address,undefined -pthread -DTEST_HARNESS=1 \
    "-DBT_REPLY_SOCK=\"/tmp/hng_bt_ack_multi.sock\"" -I"$REPO_ROOT/payload/source" -I"$SCRIPT_DIR" \
    -o "$BUILD_DIR/test_bt_ack_multi" "$SCRIPT_DIR/test_bt_ack_multi.c" "$REPO_ROOT/payload/source/bt_ack.c" \
    && HARMONY_TEST_BT_SYNC_MS=1000 timeout 60 "$BUILD_DIR/test_bt_ack_multi"
# which adapter's hub_btstack a job goes to (bt_route.c): roles, a device's btAdapter, a host
# address, the file followed when it changes, every instance's status file as one object
mkdir -p "$BUILD_DIR/bt_route"
build_test -Wall -Wextra -O1 -g -fsanitize=address,undefined -pthread -DTEST_HARNESS=1 \
    "-DBT_ROUTE_STATUS_FILE=\"$BUILD_DIR/bt_route/hub_btstack_status.json\"" -I"$REPO_ROOT/payload/source" \
    -o "$BUILD_DIR/test_bt_route" "$SCRIPT_DIR/test_bt_route.c" "$REPO_ROOT/payload/source/bt_route.c" \
    "$REPO_ROOT/payload/source/bt_adapters.c" "$REPO_ROOT/payload/source/cJSON.c" -lm \
    && HARMONY_TEST_BT_ADAPTERS="$BUILD_DIR/bt_route/bt_adapters.json" timeout 60 "$BUILD_DIR/test_bt_route"
# HID pages per keyboard host: names, descriptor parts, class of device, key translation
build_test -Wall -Wextra -O1 -g -fsanitize=address,undefined -I"$REPO_ROOT/payload/source/hub_btstack" \
    -o "$BUILD_DIR/test_bt_pages" "$SCRIPT_DIR/test_bt_pages.c" && "$BUILD_DIR/test_bt_pages"
# adv_listen's report filter and datagram
build_test -Wall -Wextra -O2 -I"$REPO_ROOT/payload/source/hub_btstack" -o "$BUILD_DIR/test_bt_listen_report" "$SCRIPT_DIR/test_bt_listen_report.c" && "$BUILD_DIR/test_bt_listen_report"
# userspace BCSP transport framing, CRC-16, LE handshake, reliable seq/ack and duplicate rejection
mkdir -p "$BUILD_DIR/bcsp_inc"
cat > "$BUILD_DIR/bcsp_inc/btstack_debug.h" <<'BCSP_EOF'
#ifndef BTSTACK_DEBUG_H
#define BTSTACK_DEBUG_H
#endif
BCSP_EOF
cat > "$BUILD_DIR/bcsp_inc/btstack_defines.h" <<'BCSP_EOF'
#ifndef BTSTACK_DEFINES_H
#define BTSTACK_DEFINES_H
#endif
BCSP_EOF
cat > "$BUILD_DIR/bcsp_inc/btstack_run_loop.h" <<'BCSP_EOF'
#ifndef BTSTACK_RUN_LOOP_H
#define BTSTACK_RUN_LOOP_H
#include <stdint.h>
typedef enum { DATA_SOURCE_CALLBACK_READ = 1 } btstack_data_source_callback_type_t;
typedef struct btstack_data_source {
    struct { int fd; } source;
} btstack_data_source_t;
typedef struct btstack_timer_source {
    int dummy;
} btstack_timer_source_t;
void btstack_run_loop_add_data_source(btstack_data_source_t *ds);
int btstack_run_loop_remove_data_source(btstack_data_source_t *ds);
void btstack_run_loop_set_data_source_fd(btstack_data_source_t *ds, int fd);
void btstack_run_loop_set_data_source_handler(btstack_data_source_t *ds, void (*h)(btstack_data_source_t *, btstack_data_source_callback_type_t));
void btstack_run_loop_enable_data_source_callbacks(btstack_data_source_t *ds, uint16_t mask);
void btstack_run_loop_set_timer(btstack_timer_source_t *ts, uint32_t ms);
void btstack_run_loop_set_timer_handler(btstack_timer_source_t *ts, void (*h)(btstack_timer_source_t *));
void btstack_run_loop_add_timer(btstack_timer_source_t *ts);
int btstack_run_loop_remove_timer(btstack_timer_source_t *ts);
#endif
BCSP_EOF
cat > "$BUILD_DIR/bcsp_inc/hci.h" <<'BCSP_EOF'
#ifndef HCI_H
#define HCI_H
#define HCI_COMMAND_DATA_PACKET 0x01
#define HCI_ACL_DATA_PACKET     0x02
#define HCI_SCO_DATA_PACKET     0x03
#define HCI_EVENT_PACKET        0x04
#define HCI_EVENT_TRANSPORT_PACKET_SENT 0x6E
#define HCI_INCOMING_PRE_BUFFER_SIZE 14
#endif
BCSP_EOF
cat > "$BUILD_DIR/bcsp_inc/hci_transport.h" <<'BCSP_EOF'
#ifndef HCI_TRANSPORT_H
#define HCI_TRANSPORT_H
#include <stdint.h>
typedef enum {
    HCI_TRANSPORT_CONFIG_UART = 0
} hci_transport_config_type_t;
typedef struct {
    const char *name;
    void (*init)(const void *config);
    int (*open)(void);
    int (*close)(void);
    void (*register_packet_handler)(void (*handler)(uint8_t packet_type, uint8_t *packet, uint16_t size));
    int (*can_send_packet_now)(uint8_t packet_type);
    int (*send_packet)(uint8_t packet_type, uint8_t *packet, int size);
    int (*set_baudrate)(uint32_t baudrate);
    void (*reset_link)(void);
    int (*set_sco_config)(uint16_t voice_setting, int num_connections);
} hci_transport_t;
#endif
BCSP_EOF
build_test -Wall -Wextra -O1 -g -fsanitize=address,undefined -Wl,--wrap=write -I"$BUILD_DIR/bcsp_inc" -I"$REPO_ROOT/payload/source/hub_btstack" \
    -o "$BUILD_DIR/test_bt_bcsp" "$SCRIPT_DIR/test_bt_bcsp.c" "$REPO_ROOT/payload/source/hub_btstack/hci_transport_bcsp.c" \
    && "$BUILD_DIR/test_bt_bcsp"
# bt_page from another address on that chip: bt_page_once.c with a fake transport
for h in bluetooth btstack_memory btstack_run_loop_posix btstack_util; do : > "$BUILD_DIR/bcsp_inc/$h.h"; done
build_test -Wall -Wextra -O1 -g -fsanitize=address,undefined -I"$BUILD_DIR/bcsp_inc" -I"$REPO_ROOT/payload/source/hub_btstack" \
    -o "$BUILD_DIR/test_bt_page_once" "$SCRIPT_DIR/test_bt_page_once.c" && "$BUILD_DIR/test_bt_page_once"
# hub_daemon side: addresses and pipe fields checked, release_all, button event slot, Bluetooth off
python3 "$SCRIPT_DIR/test_bt_api_checks.py"
# issue 294: POST /api/bt-pairing profile, POST /api/bt-pairing-pin, PS3:<hex> key lines
python3 "$SCRIPT_DIR/test_bt_pairing_pin_api.py"
# the HA fixtures carry every field of hub_btstack's status file (pin, hosts[].profile)
python3 "$SCRIPT_DIR/test_ha_fixtures_bt.py"
# roadmap 3.3: request ids, ACK/NACK replies, link events and HELLO resync in hub_daemon,
# the REST "wait" answer, and an older hub_btstack (no HELLO) beside a new hub_daemon
python3 "$SCRIPT_DIR/test_bt_ack.py"
# saved Bluetooth scripts through hub_daemon: save checks, errors of every route, the three ways to stop one
python3 "$SCRIPT_DIR/test_bt_script_hub.py"
# a host's advertised identity (btVendorId, btProductId, btName): device-save, the sanitizer, read back
python3 "$SCRIPT_DIR/test_bt_identity_api.py"
# more than one Bluetooth adapter: GET/POST /api/bt/adapters, a device's btAdapter and its repair flag
python3 "$SCRIPT_DIR/test_bt_adapters_api.py"
# Classic Bluetooth settings (disable sniff mode): persistence, link policy, reload_settings hook
build_test -Wall -Wextra -Wno-format-truncation -O1 -g -fsanitize=address,undefined -I"$REPO_ROOT/payload/source" -I"$REPO_ROOT/payload/source/hub_btstack" \
    -o "$BUILD_DIR/test_bt_settings" "$SCRIPT_DIR/test_bt_settings.c" \
    "$REPO_ROOT/payload/source/hub_btstack/bt_reconnect_queue.c" "$REPO_ROOT/payload/source/hub_btstack/bt_status_json.c" \
    "$REPO_ROOT/payload/source/hub_btstack/bt_le_pair_window.c" "$REPO_ROOT/payload/source/cJSON.c" "$REPO_ROOT/payload/source/harmony_limits.c" -lm \
    && "$BUILD_DIR/test_bt_settings"
# The link policy of the Classic links (bt_link_policy.c): what is sent when the setting or a link changes
build_test -Wall -Wextra -Wno-format-truncation -O1 -g -fsanitize=address,undefined -I"$REPO_ROOT/payload/source" -I"$REPO_ROOT/payload/source/hub_btstack" \
    -o "$BUILD_DIR/test_bt_link_policy" "$SCRIPT_DIR/test_bt_link_policy.c" \
    "$REPO_ROOT/payload/source/hub_btstack/bt_reconnect_queue.c" "$REPO_ROOT/payload/source/hub_btstack/bt_status_json.c" \
    "$REPO_ROOT/payload/source/hub_btstack/bt_le_pair_window.c" "$REPO_ROOT/payload/source/cJSON.c" "$REPO_ROOT/payload/source/harmony_limits.c" -lm \
    && "$BUILD_DIR/test_bt_link_policy"
# Hub-wide Classic Bluetooth settings API: GET/POST /api/bt/settings, validation, backup, admin auth
python3 "$SCRIPT_DIR/test_bt_settings_api.py"
