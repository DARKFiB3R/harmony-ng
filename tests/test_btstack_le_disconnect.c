/*
 * The real BTstack (build/tmp/btstack with build/patches/btstack.patch) against a fake controller
 * with one BLE HID remote behind it: a link that ends must leave no GATT client behind, must not
 * loop in gatt_client_run() (#1037) and must not use a freed HID client. BTstack's own att_db.c
 * answers as the remote. Run by tests/test_btstack_le_disconnect.sh, which needs the BTstack
 * sources of the Hub build.
 *
 *   test_btstack_le_disconnect <answers> [mtu]
 *
 * The link is lost after the remote has answered <answers> ATT requests (-1: when the HID client is
 * connected and idle). Then a second link gets the same handle and must connect completely.
 */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "btstack.h"
#include "ble/att_db_util.h"
#include "ble/le_device_db_tlv.h"
#include "btstack_run_loop_base.h"
#include "btstack_tlv_none.h"

#define HANDLE 0x004d
#define PEER_MTU_DEFAULT 23

/* ---- run loop on a clock of its own ---- */
static uint32_t s_now_ms;

static uint32_t rl_time(void) { return s_now_ms; }
static void rl_set_timer(btstack_timer_source_t *ts, uint32_t ms) { ts->timeout = s_now_ms + ms; }
static const btstack_run_loop_t s_run_loop = {
    .init = btstack_run_loop_base_init,
    .add_data_source = btstack_run_loop_base_add_data_source,
    .remove_data_source = btstack_run_loop_base_remove_data_source,
    .enable_data_source_callbacks = btstack_run_loop_base_enable_data_source_callbacks,
    .disable_data_source_callbacks = btstack_run_loop_base_disable_data_source_callbacks,
    .set_timer = rl_set_timer,
    .add_timer = btstack_run_loop_base_add_timer,
    .remove_timer = btstack_run_loop_base_remove_timer,
    .get_time_ms = rl_time,
    .execute_on_main_thread = btstack_run_loop_base_add_callback,
};

/* ---- the controller and the remote ---- */
typedef struct { uint8_t type; uint16_t len; uint8_t data[300]; } pkt_t;
static pkt_t s_q[64];
static unsigned s_q_head, s_q_tail;
static void (*s_host)(uint8_t type, uint8_t *packet, uint16_t size);

static int s_linked;         /* the remote is connected */
static int s_answers_left;   /* ATT requests it still answers; -1: all */
static int s_att_requests;   /* ATT requests since the link came up */
static int s_mtu_requests;
static att_connection_t s_att;
static uint16_t s_peer_mtu = PEER_MTU_DEFAULT;

static void to_host(uint8_t type, const uint8_t *data, uint16_t len) {
    pkt_t *p = &s_q[s_q_tail++ % 64];
    assert(s_q_tail - s_q_head <= 64 && len <= sizeof(p->data));
    p->type = type;
    p->len = len;
    memcpy(p->data, data, len);
}

static void on_command(const uint8_t *cmd) {
    uint16_t op = little_endian_read_16(cmd, 0);
    uint8_t ev[260] = {HCI_EVENT_COMMAND_COMPLETE, 0, 1, cmd[0], cmd[1], 0};
    uint16_t len = 6 + 80;
    if (op == 0x1001) ev[6] = 0x06;                  /* local version: Bluetooth 4.0 */
    if (op == 0x1003) ev[6 + 4] = 0x40;               /* local features: LE */
    if (op == 0x2002) {                              /* 8 LE buffers of 251 bytes */
        little_endian_store_16(ev, 6, 251);
        ev[8] = 8;
    }
    if (op == 0x1009) memcpy(&ev[6], "\x11\x22\x33\x44\x55\x66", 6);
    if (op == 0x0c14) len = 6 + 248;                 /* local name */
    ev[1] = (uint8_t) (len - 2);
    to_host(HCI_EVENT_PACKET, ev, len);
}

static void on_acl(const uint8_t *acl, uint16_t size) {
    assert(s_linked && "a packet was sent on a closed link");
    uint16_t handle = little_endian_read_16(acl, 0) & 0x0fff;
    uint8_t done[7] = {HCI_EVENT_NUMBER_OF_COMPLETED_PACKETS, 5, 1};
    little_endian_store_16(done, 3, handle);
    little_endian_store_16(done, 5, 1);
    to_host(HCI_EVENT_PACKET, done, sizeof(done));
    if (little_endian_read_16(acl, 6) != L2CAP_CID_ATTRIBUTE_PROTOCOL) return;

    uint8_t req[300], rsp[300];
    uint16_t len = (uint16_t) (size - 8);
    memcpy(req, acl + 8, len);
    s_att_requests++;
    if (req[0] == ATT_EXCHANGE_MTU_REQUEST) s_mtu_requests++;
    if (s_answers_left == 0) return;
    if (s_answers_left > 0) s_answers_left--;
    uint16_t n = att_handle_request(&s_att, req, len, rsp + 8);
    if (n == 0) return;
    little_endian_store_16(rsp, 0, HANDLE | 0x2000);
    little_endian_store_16(rsp, 2, n + 4);
    little_endian_store_16(rsp, 4, n);
    little_endian_store_16(rsp, 6, L2CAP_CID_ATTRIBUTE_PROTOCOL);
    to_host(HCI_ACL_DATA_PACKET, rsp, n + 8);
}

static void tr_init(const void *config) { (void) config; }
static int tr_ok(void) { return 0; }
static void tr_register(void (*h)(uint8_t, uint8_t *, uint16_t)) { s_host = h; }
static int tr_send(uint8_t type, uint8_t *packet, int size) {
    if (type == HCI_COMMAND_DATA_PACKET) on_command(packet);
    if (type == HCI_ACL_DATA_PACKET) on_acl(packet, (uint16_t) size);
    return 0;
}
static const hci_transport_t s_transport = {
    .name = "fake", .init = tr_init, .open = tr_ok, .close = tr_ok,
    .register_packet_handler = tr_register, .send_packet = tr_send,
};

/* Delivers what is queued and runs the timers for <ms> */
static void run(unsigned ms) {
    uint32_t end = s_now_ms + ms;
    for (;;) {
        while (s_q_head != s_q_tail) {
            static uint8_t buf[HCI_INCOMING_PRE_BUFFER_SIZE + 300];
            pkt_t *p = &s_q[s_q_head++ % 64];
            uint8_t type = p->type;
            uint16_t len = p->len;
            memcpy(buf + HCI_INCOMING_PRE_BUFFER_SIZE, p->data, len);
            s_host(type, buf + HCI_INCOMING_PRE_BUFFER_SIZE, len);
            btstack_run_loop_base_execute_callbacks();
        }
        if (s_now_ms == end) return;
        s_now_ms++;
        btstack_run_loop_base_process_timers(s_now_ms);
        btstack_run_loop_base_execute_callbacks();
    }
}

static void link_up(int answers) {
    uint8_t ev[21] = {HCI_EVENT_LE_META, 19, HCI_SUBEVENT_LE_CONNECTION_COMPLETE, 0};
    little_endian_store_16(ev, 4, HANDLE);
    ev[6] = 0;                                       /* this side is the central */
    memcpy(&ev[8], "\x01\x02\x03\x04\x05\xc6", 6);
    little_endian_store_16(ev, 14, 24);
    little_endian_store_16(ev, 18, 400);
    memset(&s_att, 0, sizeof(s_att));
    s_att.con_handle = HANDLE;
    s_att.mtu = ATT_DEFAULT_MTU;
    s_att.max_mtu = s_peer_mtu;
    s_answers_left = answers;
    s_att_requests = s_mtu_requests = 0;
    s_linked = 1;
    to_host(HCI_EVENT_PACKET, ev, sizeof(ev));
    run(50);
}

static void link_lost(void) {
    uint8_t ev[6] = {HCI_EVENT_DISCONNECTION_COMPLETE, 4, 0, 0, 0, 0x08};
    little_endian_store_16(ev, 3, HANDLE);
    s_linked = 0;
    s_q_head = s_q_tail;                             /* what was under way is lost too */
    to_host(HCI_EVENT_PACKET, ev, sizeof(ev));
    run(50);
}

/* ---- the application ---- */
static int s_hid_connected, s_hid_failed, s_hid_gone;
static uint8_t s_descriptor_storage[512];

static void on_hid(uint8_t type, uint16_t channel, uint8_t *packet, uint16_t size) {
    (void) channel; (void) size;
    if (type != HCI_EVENT_PACKET || hci_event_packet_get_type(packet) != HCI_EVENT_GATTSERVICE_META) return;
    switch (hci_event_gattservice_meta_get_subevent_code(packet)) {
        case GATTSERVICE_SUBEVENT_HID_SERVICE_CONNECTED:
            if (gattservice_subevent_hid_service_connected_get_status(packet) == 0) s_hid_connected++;
            else s_hid_failed++;
            break;
        case GATTSERVICE_SUBEVENT_HID_SERVICE_DISCONNECTED: s_hid_gone++; break;
        default: break;
    }
}

static int remote_write(hci_con_handle_t con, uint16_t handle, uint16_t mode, uint16_t offset,
                        uint8_t *data, uint16_t len) {
    (void) con; (void) handle; (void) mode; (void) offset; (void) data; (void) len;
    return 0;
}

static void remote_db(void) {
    static uint8_t map[] = {0x05, 0x01, 0x09, 0x06, 0xa1, 0x01, 0x85, 0x01, 0x05, 0x07, 0x19, 0x00,
                            0x29, 0x65, 0x15, 0x00, 0x25, 0x65, 0x75, 0x08, 0x95, 0x08, 0x81, 0x00, 0xc0};
    static uint8_t info[] = {0x11, 0x01, 0x00, 0x02}, mode[] = {1}, report[8], ref[] = {1, 1};
    att_db_util_init();
    att_db_util_add_service_uuid16(ORG_BLUETOOTH_SERVICE_HUMAN_INTERFACE_DEVICE);
    att_db_util_add_characteristic_uuid16(ORG_BLUETOOTH_CHARACTERISTIC_PROTOCOL_MODE,
        ATT_PROPERTY_READ | ATT_PROPERTY_WRITE_WITHOUT_RESPONSE | ATT_PROPERTY_DYNAMIC, 0, 0, mode, sizeof(mode));
    att_db_util_add_characteristic_uuid16(ORG_BLUETOOTH_CHARACTERISTIC_REPORT,
        ATT_PROPERTY_READ | ATT_PROPERTY_NOTIFY, 0, 0, report, sizeof(report));
    att_db_util_add_descriptor_uuid16(ORG_BLUETOOTH_DESCRIPTOR_REPORT_REFERENCE,
        ATT_PROPERTY_READ, 0, 0, ref, sizeof(ref));
    att_db_util_add_characteristic_uuid16(ORG_BLUETOOTH_CHARACTERISTIC_REPORT_MAP,
        ATT_PROPERTY_READ, 0, 0, map, sizeof(map));
    att_db_util_add_characteristic_uuid16(ORG_BLUETOOTH_CHARACTERISTIC_HID_INFORMATION,
        ATT_PROPERTY_READ, 0, 0, info, sizeof(info));
    att_set_db(att_db_util_get_address());
    att_set_write_callback(remote_write);
}

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s (answers %d, %d requests, hid %d/%d/%d)\n", \
    __LINE__, #c, answers, s_att_requests, s_hid_connected, s_hid_failed, s_hid_gone); return 1; } } while (0)

int main(int argc, char **argv) {
    int answers = argc > 1 ? atoi(argv[1]) : -1;
    uint16_t cid = 0;
    if (argc > 2) s_peer_mtu = (uint16_t) atoi(argv[2]);

    btstack_memory_init();
    btstack_run_loop_init(&s_run_loop);
    hci_init(&s_transport, NULL);
    le_device_db_tlv_configure(btstack_tlv_none_init_instance(), NULL);   /* no stored pairings */
    l2cap_init();
    sm_init();
    gatt_client_init();
    hids_host_init(s_descriptor_storage, sizeof(s_descriptor_storage));
    remote_db();
    hci_power_control(HCI_POWER_ON);
    run(3000);
    CHECK(hci_get_state() == HCI_STATE_WORKING);

    link_up(answers);
    CHECK(hids_host_connect(HANDLE, on_hid, HID_PROTOCOL_MODE_REPORT, &cid) == ERROR_CODE_SUCCESS);
    run(200);
    if (answers < 0) CHECK(s_hid_connected == 1 && s_hid_failed == 0);
    int first_requests = s_att_requests;
    int was_connected = s_hid_connected;
    link_lost();
    run(100);
    CHECK(was_connected ? s_hid_gone == 1 : s_hid_failed + s_hid_gone == 1);

    /* The controller gives the same handle again: a client left over from the first link would skip
     * the MTU exchange or never send a query */
    s_hid_connected = s_hid_failed = s_hid_gone = 0;
    link_up(-1);
    CHECK(hids_host_connect(HANDLE, on_hid, HID_PROTOCOL_MODE_REPORT, &cid) == ERROR_CODE_SUCCESS);
    run(200);
    CHECK(s_mtu_requests == 1);
    CHECK(s_hid_connected == 1 && s_hid_failed == 0);
    link_lost();
    CHECK(s_hid_gone == 1);
    printf("PASS: answers %d, lost after %d requests\n", answers, first_requests);
    return 0;
}
