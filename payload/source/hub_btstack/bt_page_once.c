/*
 * bt_page_once.c - a page from another BD_ADDR on the Hub's own chip (CSR8811, --bcsp)
 *
 * The CSR8811 takes a new address (PSKEY 0x0001 in RAM) only with a warm reset, which keeps the
 * settings in its RAM. BTstack cannot go on after a reset of the chip, and the process that pages
 * needs none of BTstack but the transport: so hub_btstack sets the address, resets the chip and
 * starts itself again (the same process for hub_sup) to page, then ends.
 */
#include "bt_page_once.h"

#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "btstack_memory.h"
#include "btstack_run_loop.h"
#include "btstack_run_loop_posix.h"
#include "btstack_util.h"
#include "hci.h"
#include "hci_transport_bcsp.h"

#include "bt_cmd.h"
#include "bt_state.h"

#define STEP_MS      50
#define STEP_TRIES   40 /* the transport sends one packet at a time: BTstack's may be under way */
#define PAGE_SLOTS   0x3E80 /* 10 s: a console that is off listens every 2.56 s (R2) */
#define PAGE_ONCE_MS 14000

static const char *s_tty;
static uint32_t s_baud;
static btstack_timer_source_t s_step_timer;

void bt_page_once_init(const char *tty, uint32_t baud) {
    s_tty = tty;
    s_baud = baud;
}

/* ---- hub_btstack: the address and the reset ---- */

static uint8_t s_set_addr[32];
static int s_set_addr_len;
static char s_target_arg[18], s_from_arg[18];
static int s_addr_sent, s_tries;

static void exec_pager(void) {
    char self[PATH_MAX], baud[12];
    ssize_t n = readlink("/proc/self/exe", self, sizeof(self) - 1);
    if (n > 0) {
        self[n] = '\0';
        snprintf(baud, sizeof(baud), "%u", (unsigned)s_baud);
        cleanup_cmd_socket();
        /* the UART is close-on-exec */
        execl(self, self, "--bcsp", s_tty, "--bcsp-baud", baud, "--page", s_target_arg, s_from_arg, (char *)NULL);
    }
    log_msg("bt_page: cannot start the pager, ending");
    exit(1);
}

static void start_step(btstack_timer_source_t *ts) {
    /* Free again: the chip has confirmed what was sent (one that sleeps loses the first copy) */
    bool idle = hci_transport_bcsp_instance()->can_send_packet_now(HCI_COMMAND_DATA_PACKET);
    if (idle && s_addr_sent) exec_pager();
    if (idle && !s_addr_sent) s_addr_sent = hci_send_cmd_packet(s_set_addr, s_set_addr_len) == 0;
    if (++s_tries > STEP_TRIES) {
        log_msg("bt_page: the chip did not take the address command, page dropped");
        s_target_arg[0] = '\0';
        return;
    }
    btstack_run_loop_set_timer(ts, STEP_MS);
    btstack_run_loop_add_timer(ts);
}

void bt_page_once_start(const bd_addr_t target, const bd_addr_t from, const uint8_t *csr_set_addr, int len) {
    if (s_target_arg[0]) {
        log_msg("bt_page: busy, request dropped");
        return;
    }
    if (len <= 0 || len > (int)sizeof(s_set_addr)) return;
    memcpy(s_set_addr, csr_set_addr, (size_t)len);
    s_set_addr_len = len;
    snprintf(s_target_arg, sizeof(s_target_arg), "%s", bd_addr_to_str(target));
    snprintf(s_from_arg, sizeof(s_from_arg), "%s", bd_addr_to_str(from));
    s_addr_sent = s_tries = 0;
    btstack_run_loop_set_timer_handler(&s_step_timer, start_step);
    start_step(&s_step_timer);
}

/* ---- the second start: the page ---- */

static bd_addr_t s_target, s_from;
static const hci_transport_t *s_bcsp;
static int s_result = 1, s_sent, s_next;

static void page_end(int result, const char *msg) {
    log_msg(msg);
    s_result = result;
    btstack_run_loop_trigger_exit();
}

static void page_timeout(btstack_timer_source_t *ts) {
    (void)ts;
    page_end(1, "bt_page: no Connection Complete for the target, page ended");
}

/* One command after the other: each goes out when the one before it is complete */
static void send_next(void) {
    uint8_t cmds[3][16] = {
        { 0x09, 0x10, 0 },                                        /* Read_BD_ADDR */
        { 0x18, 0x0C, 2, PAGE_SLOTS & 0xFF, PAGE_SLOTS >> 8 },    /* Write_Page_Timeout */
        { 0x05, 0x04, 13, 0, 0, 0, 0, 0, 0, 0x18, 0xCC,           /* Create_Connection, DM1 to DH5, */
          0x02, 0x00, 0x00, 0x00, 0x01 },                         /* R2, a role switch allowed */
    };
    if (s_next > 2 || s_sent > s_next || !s_bcsp->can_send_packet_now(HCI_COMMAND_DATA_PACKET)) return;
    reverse_bd_addr(s_target, &cmds[2][3]);
    if (s_bcsp->send_packet(HCI_COMMAND_DATA_PACKET, cmds[s_next], 3 + cmds[s_next][2]) == 0) s_sent = s_next + 1;
}

static void page_packet(uint8_t type, uint8_t *p, uint16_t size) {
    char msg[128];
    bd_addr_t addr;
    if (type != HCI_EVENT_PACKET || size < 2) return;
    if (p[0] == HCI_EVENT_COMMAND_COMPLETE && size >= 6 && s_sent == s_next + 1) {
        uint16_t op = little_endian_read_16(p, 3);
        if (op == 0x1009 && s_next == 0 && size >= 12) {
            reverse_bd_addr(&p[6], addr);
            if (memcmp(addr, s_from, 6) != 0) {
                snprintf(msg, sizeof(msg), "bt_page: the chip kept its address %s, page dropped", bd_addr_to_str(addr));
                page_end(1, msg);
                return;
            }
            s_next = 1;
        } else if (op == 0x0C18 && s_next == 1) {
            snprintf(msg, sizeof(msg), "bt_page: Paging %s as ", bd_addr_to_str(s_target));
            snprintf(msg + strlen(msg), sizeof(msg) - strlen(msg), "%s", bd_addr_to_str(s_from));
            log_msg(msg);
            s_next = 2;
        }
    } else if (p[0] == HCI_EVENT_COMMAND_STATUS && size >= 6 && little_endian_read_16(p, 4) == 0x0405 && p[2] != 0) {
        snprintf(msg, sizeof(msg), "bt_page: Create Connection refused, status=0x%02x", p[2]);
        page_end(1, msg);
        return;
    } else if (p[0] == HCI_EVENT_CONNECTION_COMPLETE && size >= 11) {
        reverse_bd_addr(&p[5], addr);
        if (memcmp(addr, s_target, 6) != 0) return;
        snprintf(msg, sizeof(msg), "bt_page: Complete for %s status=0x%02x", bd_addr_to_str(addr), p[2]);
        /* 0x13: the target answered and ended the link itself */
        page_end(p[2] == 0 || p[2] == 0x13 ? 0 : 1, msg);
        return;
    }
    send_next();
}

int bt_page_once_run(const char *target, const char *from) {
    static hci_transport_config_bcsp_t cfg = { .type = HCI_TRANSPORT_CONFIG_UART, .use_crc = 1, .preopened_fd = -1 };
    if (!s_tty || !sscanf_bd_addr(target, s_target) || !sscanf_bd_addr(from, s_from)) return 2;
    cfg.device_path = s_tty;
    cfg.baudrate = s_baud;
    btstack_memory_init();
    btstack_run_loop_init(btstack_run_loop_posix_get_instance());
    s_bcsp = hci_transport_bcsp_instance();
    s_bcsp->init(&cfg);
    s_bcsp->register_packet_handler(page_packet);
    btstack_run_loop_set_timer(&s_step_timer, PAGE_ONCE_MS);
    btstack_run_loop_set_timer_handler(&s_step_timer, page_timeout);
    btstack_run_loop_add_timer(&s_step_timer);
    /* with the reset the chip takes its new address */
    if (hci_transport_bcsp_reset_chip(s_tty, s_baud) != 0 || s_bcsp->open() != 0) return 1;
    btstack_run_loop_execute();
    s_bcsp->close();
    return s_result;
}
