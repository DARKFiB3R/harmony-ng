/* hub_btstack's pager (bt_page_once.c), with a chip that answers its commands: the page goes out only
 * from the address asked for, and what the target answers gives the exit code. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* what bt_page_once.c takes from BTstack and the rest of hub_btstack */
#define HARMONY_BT_CMD_H
#define HARMONY_BT_STATE_H
#define HCI_EVENT_COMMAND_COMPLETE 0x0E
#define HCI_EVENT_COMMAND_STATUS 0x0F
#define HCI_EVENT_CONNECTION_COMPLETE 0x03
typedef uint8_t bd_addr_t[6];
static char s_log[512];
static void log_msg(const char *m) { snprintf(s_log, sizeof(s_log), "%s", m); }
static void cleanup_cmd_socket(void) {}
static int hci_send_cmd_packet(uint8_t *p, int n) { (void)p; (void)n; return 0; }
static void btstack_memory_init(void) {}
static const void *btstack_run_loop_posix_get_instance(void) { return NULL; }
static void btstack_run_loop_init(const void *r) { (void)r; }
static uint16_t little_endian_read_16(const uint8_t *b, int i) { return (uint16_t)(b[i] | b[i + 1] << 8); }
static void reverse_bd_addr(const uint8_t *s, uint8_t *d) { for (int i = 0; i < 6; i++) d[i] = s[5 - i]; }
static int sscanf_bd_addr(const char *s, uint8_t *a) {
    return sscanf(s, "%2hhx:%2hhx:%2hhx:%2hhx:%2hhx:%2hhx", &a[0], &a[1], &a[2], &a[3], &a[4], &a[5]) == 6;
}
static const char *bd_addr_to_str(const uint8_t *a) {
    static char s[18];
    snprintf(s, sizeof(s), "%02X:%02X:%02X:%02X:%02X:%02X", a[0], a[1], a[2], a[3], a[4], a[5]);
    return s;
}
static bool s_exit;
static void btstack_run_loop_trigger_exit(void) { s_exit = true; }
static void btstack_run_loop_execute(void);

#include "../payload/source/hub_btstack/bt_page_once.c"

static void (*s_timer_cb)(btstack_timer_source_t *);
void btstack_run_loop_set_timer(btstack_timer_source_t *ts, uint32_t ms) { (void)ts; (void)ms; }
void btstack_run_loop_set_timer_handler(btstack_timer_source_t *ts, void (*h)(btstack_timer_source_t *)) { (void)ts; s_timer_cb = h; }
void btstack_run_loop_add_timer(btstack_timer_source_t *ts) { (void)ts; }

/* the chip */
static const uint8_t TARGET[6] = { 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0x01 }, FROM[6] = { 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC };
static uint8_t s_chip_addr[6], s_cmd[32];
static int s_cmds, s_pages, s_resets, s_page_status; /* -1: no answer, -2: the command is refused */
static void (*s_handler)(uint8_t, uint8_t *, uint16_t);
static void t_init(const void *c) { (void)c; }
static int t_open(void) { return 0; }
static void t_register(void (*h)(uint8_t, uint8_t *, uint16_t)) { s_handler = h; }
static int t_can_send(uint8_t type) { (void)type; return s_cmds == 0; }
static int t_send(uint8_t type, uint8_t *p, int n) {
    (void)type;
    assert(s_cmds == 0 && n <= (int)sizeof(s_cmd) && n == 3 + p[2]); /* one at a time */
    memcpy(s_cmd, p, (size_t)n);
    s_cmds = 1;
    return 0;
}
static const hci_transport_t T = { .init = t_init, .open = t_open, .close = t_open, .register_packet_handler = t_register,
                                   .can_send_packet_now = t_can_send, .send_packet = t_send };
const hci_transport_t *hci_transport_bcsp_instance(void) { return &T; }
int hci_transport_bcsp_reset_chip(const char *dev, uint32_t baud) { s_resets += strcmp(dev, "/dev/ttyS0") == 0 && baud == 115200; return 0; }

static void btstack_run_loop_execute(void) {
    uint8_t sent[2] = { HCI_EVENT_TRANSPORT_PACKET_SENT, 0 };
    s_handler(HCI_EVENT_PACKET, sent, 2); /* the link is up */
    for (int i = 0; i < 20 && !s_exit; i++) {
        uint8_t e[16] = { HCI_EVENT_COMMAND_COMPLETE, 10, 1, s_cmd[0], s_cmd[1], 0 };
        if (!s_cmds) break;
        s_cmds = 0;
        s_handler(HCI_EVENT_PACKET, sent, 2); /* the ACK alone starts nothing */
        assert(s_cmds == 0);
        uint16_t op = little_endian_read_16(s_cmd, 0);
        if (op == 0x1009) reverse_bd_addr(s_chip_addr, &e[6]);
        if (op == 0x0405) {
            uint8_t t[6];
            reverse_bd_addr(&s_cmd[3], t);
            assert(memcmp(t, TARGET, 6) == 0 && s_cmd[11] == 2 && s_cmd[15] == 1); /* R2, a role switch */
            s_pages++;
            uint8_t st[6] = { HCI_EVENT_COMMAND_STATUS, 4, s_page_status == -2 ? 0x0C : 0, 1, 0x05, 0x04 };
            s_handler(HCI_EVENT_PACKET, st, 6);
            if (s_page_status < 0) continue;
            uint8_t cc[13] = { HCI_EVENT_CONNECTION_COMPLETE, 11, (uint8_t)s_page_status, 1, 0 };
            s_handler(HCI_EVENT_PACKET, cc, 13); /* another device's */
            assert(!s_exit);
            reverse_bd_addr(TARGET, &cc[5]);
            s_handler(HCI_EVENT_PACKET, cc, 13);
            continue;
        }
        s_handler(HCI_EVENT_PACKET, e, 12);
    }
    if (!s_exit) s_timer_cb(NULL);
    assert(s_exit);
}

static int page(const uint8_t *chip, int status) {
    memcpy(s_chip_addr, chip, 6);
    s_page_status = status;
    s_exit = false;
    s_cmds = s_pages = s_resets = s_next = s_sent = 0;
    s_result = 1;
    return bt_page_once_run("AA:BB:CC:DD:EE:01", "12:34:56:78:9A:BC");
}

int main(void) {
    assert(bt_page_once_run("AA:BB:CC:DD:EE:01", "12:34:56:78:9A:BC") == 2); /* no --bcsp */
    bt_page_once_init("/dev/ttyS0", 115200);
    assert(bt_page_once_run("AA:BB", "12:34:56:78:9A:BC") == 2);
    assert(page(FROM, 0x00) == 0 && s_pages == 1 && s_resets == 1);
    assert(page(FROM, 0x13) == 0);  /* the console ended the link itself */
    assert(page(FROM, 0x04) == 1 && s_pages == 1);
    assert(page(TARGET, 0x00) == 1 && s_pages == 0 && strstr(s_log, "kept its address"));
    assert(page(FROM, -1) == 1 && strstr(s_log, "no Connection Complete"));
    assert(page(FROM, -2) == 1 && strstr(s_log, "refused"));
    puts("PASS test_bt_page_once");
    return 0;
}
