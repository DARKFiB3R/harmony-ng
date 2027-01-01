/*
 * Host unit test for hci_transport_bcsp.c: verifies SLIP escaping of 0xC0/0xDB,
 * header checksum, CCITT CRC-16, LE SYNC/CONF handshake, reliable HCI command
 * send + ACK + event receive, duplicate/out-of-order rejection, and the chip's reset.
 */
#define _GNU_SOURCE
#include <assert.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include "btstack_run_loop.h"
#include "hci.h"
#include "hci_transport_bcsp.h"

/* Minimal stub run loop for unit testing */
static btstack_data_source_t *s_ds = NULL;
static btstack_timer_source_t *s_tm = NULL;
static void (*s_tm_cb)(btstack_timer_source_t *) = NULL;
static void (*s_ds_cb)(btstack_data_source_t *, btstack_data_source_callback_type_t) = NULL;

void btstack_run_loop_add_data_source(btstack_data_source_t *ds) { s_ds = ds; }
int btstack_run_loop_remove_data_source(btstack_data_source_t *ds) { if (s_ds == ds) s_ds = NULL; return 0; }
void btstack_run_loop_set_data_source_fd(btstack_data_source_t *ds, int fd) { ds->source.fd = fd; }
void btstack_run_loop_set_data_source_handler(btstack_data_source_t *ds, void (*h)(btstack_data_source_t *, btstack_data_source_callback_type_t)) { s_ds_cb = h; }
void btstack_run_loop_enable_data_source_callbacks(btstack_data_source_t *ds, uint16_t mask) { (void)ds; (void)mask; }
void btstack_run_loop_set_timer(btstack_timer_source_t *ts, uint32_t ms) { (void)ms; s_tm = ts; }
void btstack_run_loop_set_timer_handler(btstack_timer_source_t *ts, void (*h)(btstack_timer_source_t *)) { (void)ts; s_tm_cb = h; }
void btstack_run_loop_add_timer(btstack_timer_source_t *ts) { s_tm = ts; }
int btstack_run_loop_remove_timer(btstack_timer_source_t *ts) { if (s_tm == ts) s_tm = NULL; return 0; }

void log_msg(const char *msg) { (void)msg; }

/* a UART that takes nothing (write() returns 0), counted */
static int s_write_zero, s_writes;
ssize_t __real_write(int fd, const void *buf, size_t n);
ssize_t __wrap_write(int fd, const void *buf, size_t n) {
    if (!s_write_zero) return __real_write(fd, buf, n);
    s_writes++;
    return 0;
}

static int s_sent_events = 0;
static int s_rx_events = 0;
static uint8_t s_last_evt[64];
static uint16_t s_last_evt_len = 0;

static void on_pkt(uint8_t type, uint8_t *pkt, uint16_t sz) {
    if (sz != 2 || pkt[0] != HCI_EVENT_TRANSPORT_PACKET_SENT) memset(pkt - HCI_INCOMING_PRE_BUFFER_SIZE, 0, HCI_INCOMING_PRE_BUFFER_SIZE); /* as BTstack does */
    if (type == HCI_EVENT_PACKET && sz == 2 && pkt[0] == HCI_EVENT_TRANSPORT_PACKET_SENT) {
        s_sent_events++;
        return;
    }
    if (type == HCI_EVENT_PACKET && sz <= sizeof(s_last_evt)) {
        memcpy(s_last_evt, pkt, sz);
        s_last_evt_len = sz;
        s_rx_events++;
    }
}

static int peer_send(int fd, uint8_t seq, uint8_t ack, int rel, int dic, uint8_t ch, const uint8_t *pl, int len) {
    uint8_t raw[512];
    uint8_t h[4];
    h[0] = (uint8_t)((seq & 7) | ((ack & 7) << 3) | (dic ? 0x40 : 0) | (rel ? 0x80 : 0));
    h[1] = (uint8_t)((ch & 0x0F) | ((len & 0x0F) << 4));
    h[2] = (uint8_t)((len >> 4) & 0xFF);
    h[3] = bcsp_header_checksum(h[0], h[1], h[2]);
    int n = 0;
    raw[n++] = 0xC0;
    uint8_t tmp[256];
    memcpy(tmp, h, 4);
    if (len > 0) memcpy(tmp + 4, pl, (size_t)len);
    int tot = 4 + len;
    if (dic) {
        uint16_t c = bcsp_crc_ccitt(tmp, tot);
        tmp[tot++] = (uint8_t)(c >> 8);
        tmp[tot++] = (uint8_t)(c & 0xFF);
    }
    for (int i = 0; i < tot; i++) {
        if (tmp[i] == 0xC0) { raw[n++] = 0xDB; raw[n++] = 0xDC; }
        else if (tmp[i] == 0xDB) { raw[n++] = 0xDB; raw[n++] = 0xDD; }
        else raw[n++] = tmp[i];
    }
    raw[n++] = 0xC0;
    return (int)write(fd, raw, (size_t)n);
}

static int peer_recv_frame(int fd, uint8_t *out, int cap) {
    uint8_t b;
    int synced = 0, esc = 0, n = 0;
    for (;;) {
        ssize_t r = read(fd, &b, 1);
        assert(r == 1);
        if (b == 0xC0) {
            if (synced && n >= 4) return n;
            synced = 1; n = 0; esc = 0;
            continue;
        }
        if (!synced) continue;
        if (esc) { esc = 0; b = (b == 0xDC) ? 0xC0 : 0xDB; }
        else if (b == 0xDB) { esc = 1; continue; }
        assert(n < cap);
        out[n++] = b;
    }
}

/* what f does ends the process with exit(1), as a lost chip must */
static int ends(void (*f)(int fd), int fd) {
    fflush(NULL);
    pid_t p = fork();
    if (p == 0) { f(fd); _exit(0); }
    int st = 0;
    assert(waitpid(p, &st, 0) == p);
    return WIFEXITED(st) && WEXITSTATUS(st) == 1;
}
static int s_timers; /* how often the timer runs */
static void run_timers(int fd) { (void)fd; for (int i = 0; i < s_timers; i++) s_tm_cb(s_tm); }
static void peer_sync(int fd) {
    const uint8_t sync[4] = { 0xDA, 0xDC, 0xED, 0xED };
    assert(peer_send(fd, 0, 0, 0, 0, 1, sync, 4) > 0);
    s_ds_cb(s_ds, DATA_SOURCE_CALLBACK_READ);
}

int main(void) {
    int sp[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sp) == 0);

    hci_transport_config_bcsp_t cfg = {
        .type = HCI_TRANSPORT_CONFIG_UART,
        .device_path = NULL,
        .baudrate = 115200,
        .use_crc = 1,
        .preopened_fd = sp[0],
    };
    const hci_transport_t *t = hci_transport_bcsp_instance();
    t->init(&cfg);
    t->register_packet_handler(on_pkt);
    assert(t->open() == 0);
    assert(!t->can_send_packet_now(HCI_COMMAND_DATA_PACKET));

    uint8_t f[256];
    /* 1. Transport sends SYNC */
    int n = peer_recv_frame(sp[1], f, sizeof(f));
    assert(n == 8 && (f[1] & 0x0F) == 1 && f[4] == 0xDA && f[5] == 0xDC);

    /* A chip that does not answer: 20 tries, then the end */
    s_timers = 20;
    assert(!ends(run_timers, sp[1]));
    s_timers = 21;
    assert(ends(run_timers, sp[1]));
    for (int i = 0; i < 40; i++) peer_recv_frame(sp[1], f, sizeof(f));

    /* A SYNC before the link is up is answered */
    peer_sync(sp[1]);
    n = peer_recv_frame(sp[1], f, sizeof(f));
    assert(n == 8 && f[4] == 0xAC && f[5] == 0xAF);

    /* 2. Peer sends SYNC_RESP -> transport sends CONF */
    const uint8_t sync_resp[4] = { 0xAC, 0xAF, 0xEF, 0xEE };
    assert(peer_send(sp[1], 0, 0, 0, 0, 1, sync_resp, 4) > 0);
    s_ds_cb(s_ds, DATA_SOURCE_CALLBACK_READ);
    n = peer_recv_frame(sp[1], f, sizeof(f));
    assert(n == 8 && (f[1] & 0x0F) == 1 && f[4] == 0xAD && f[5] == 0xEF);

    /* The peer's CONF is answered with CONF_RESP */
    const uint8_t conf[4] = { 0xAD, 0xEF, 0xAC, 0xED };
    assert(peer_send(sp[1], 0, 0, 0, 0, 1, conf, 4) > 0);
    s_ds_cb(s_ds, DATA_SOURCE_CALLBACK_READ);
    n = peer_recv_frame(sp[1], f, sizeof(f));
    assert(n == 8 && f[4] == 0xDE && f[5] == 0xAD);

    /* 3. Peer sends CONF_RESP -> link ACTIVE */
    const uint8_t conf_resp[4] = { 0xDE, 0xAD, 0xD0, 0xD0 };
    assert(peer_send(sp[1], 0, 0, 0, 0, 1, conf_resp, 4) > 0);
    s_ds_cb(s_ds, DATA_SOURCE_CALLBACK_READ);
    assert(t->can_send_packet_now(HCI_COMMAND_DATA_PACKET));
    assert(s_sent_events == 1);

    /* 4. Send HCI Reset command containing SLIP-escaped 0xC0 and 0xDB bytes */
    uint8_t cmd[5] = { 0x03, 0x0C, 0x02, 0xC0, 0xDB };
    assert(t->send_packet(HCI_COMMAND_DATA_PACKET, cmd, sizeof(cmd)) == 0);
    assert(!t->can_send_packet_now(HCI_COMMAND_DATA_PACKET));
    n = peer_recv_frame(sp[1], f, sizeof(f));
    assert(n == 4 + 5 + 2);
    assert((f[0] & 0x80) != 0 && (f[0] & 7) == 0 && (f[1] & 0x0F) == 5);
    assert(memcmp(f + 4, cmd, sizeof(cmd)) == 0);

    /* 5. Retransmit timer resends identical seq=0 frame when unACKed */
    assert(s_tm_cb != NULL);
    s_tm_cb(s_tm);
    uint8_t f2[256];
    int n2 = peer_recv_frame(sp[1], f2, sizeof(f2));
    assert(n2 == n && memcmp(f, f2, (size_t)n) == 0);

    /* 6. Peer sends reliable HCI event with ack=1 -> releases tx window + delivers event */
    uint8_t evt[6] = { 0x0E, 0x04, 0x01, 0x03, 0x0C, 0x00 };
    assert(peer_send(sp[1], 0, 1, 1, 1, 5, evt, sizeof(evt)) > 0);
    s_ds_cb(s_ds, DATA_SOURCE_CALLBACK_READ);
    assert(t->can_send_packet_now(HCI_COMMAND_DATA_PACKET));
    assert(s_sent_events == 2);
    assert(s_rx_events == 1 && s_last_evt_len == sizeof(evt) && memcmp(s_last_evt, evt, sizeof(evt)) == 0);
    /* Transport sent ACK frame with ack=1 */
    n = peer_recv_frame(sp[1], f, sizeof(f));
    assert(n == 4 && (f[1] & 0x0F) == 0 && ((f[0] >> 3) & 7) == 1);

    /* 7. Duplicate seq=0 event is ignored by packet handler, still ACKed */
    assert(peer_send(sp[1], 0, 1, 1, 1, 5, evt, sizeof(evt)) > 0);
    s_ds_cb(s_ds, DATA_SOURCE_CALLBACK_READ);
    assert(s_rx_events == 1);
    n = peer_recv_frame(sp[1], f, sizeof(f));
    assert(n == 4 && ((f[0] >> 3) & 7) == 1);

    /* 8. A damaged frame is dropped and not ACKed: a wrong CRC, a wrong header checksum */
    uint8_t bad[] = { 0xC0, 0xC9, 0x15, 0x00, 0x00, 0x0E, 0x00, 0x00, 0xC0 };
    bad[4] = bcsp_header_checksum(bad[1], bad[2], bad[3]);
    uint16_t c = bcsp_crc_ccitt(bad + 1, 5);
    bad[6] = (uint8_t)(c >> 8);
    bad[7] = (uint8_t)(c ^ 1);
    assert(bad[6] != 0xC0 && bad[6] != 0xDB && bad[7] != 0xC0 && bad[7] != 0xDB);
    assert(write(sp[1], bad, sizeof(bad)) == (ssize_t)sizeof(bad));
    s_ds_cb(s_ds, DATA_SOURCE_CALLBACK_READ);
    bad[4] ^= 1;
    c = bcsp_crc_ccitt(bad + 1, 5);
    bad[6] = (uint8_t)(c >> 8);
    bad[7] = (uint8_t)c;
    assert(bad[6] != 0xC0 && bad[6] != 0xDB && bad[7] != 0xC0 && bad[7] != 0xDB);
    assert(write(sp[1], bad, sizeof(bad)) == (ssize_t)sizeof(bad));
    s_ds_cb(s_ds, DATA_SOURCE_CALLBACK_READ);
    assert(s_rx_events == 1);
    assert(recv(sp[1], f, sizeof(f), MSG_DONTWAIT) < 0);

    /* 9. Sequence numbers wrap after 7, both ways; an ACK of another frame releases nothing */
    for (int i = 1; i < 20; i++) {
        assert(t->send_packet(HCI_COMMAND_DATA_PACKET, cmd, sizeof(cmd)) == 0);
        n = peer_recv_frame(sp[1], f, sizeof(f));
        assert((f[0] & 7) == (i & 7));
        assert(peer_send(sp[1], 0, (uint8_t)i, 0, 0, 0, NULL, 0) > 0);
        s_ds_cb(s_ds, DATA_SOURCE_CALLBACK_READ);
        assert(!t->can_send_packet_now(HCI_COMMAND_DATA_PACKET));
        assert(peer_send(sp[1], (uint8_t)i, (uint8_t)(i + 1), 1, 1, 5, evt, sizeof(evt)) > 0);
        s_ds_cb(s_ds, DATA_SOURCE_CALLBACK_READ);
        assert(t->can_send_packet_now(HCI_COMMAND_DATA_PACKET));
        assert(s_rx_events == 1 + i);
        n = peer_recv_frame(sp[1], f, sizeof(f));
        assert(n == 4 && ((f[0] >> 3) & 7) == ((i + 1) & 7));
    }

    /* 10. A SYNC on a link that is up, and 12 resends without an ACK, end the process */
    assert(ends(peer_sync, sp[1]));
    assert(read(sp[0], f, sizeof(f)) <= 0); /* the child took it */
    assert(t->send_packet(HCI_COMMAND_DATA_PACKET, cmd, sizeof(cmd)) == 0);
    s_timers = 12;
    assert(!ends(run_timers, sp[1]));
    s_timers = 13;
    assert(ends(run_timers, sp[1]));

    /* 11. A UART that takes nothing: a few tries, then the frame waits for its resend */
    s_write_zero = 1;
    s_tm_cb(s_tm);
    s_write_zero = 0;
    assert(s_writes > 1 && s_writes < 20);

    assert(t->close() == 0);
    close(sp[0]);
    close(sp[1]);

    /* 12. A chip that has just started may still send SYNC when our half of the link is up: it is
     * answered. After its CONF it is a restart. */
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sp) == 0);
    cfg.preopened_fd = sp[0];
    assert(t->open() == 0);
    assert(peer_send(sp[1], 0, 0, 0, 0, 1, sync_resp, 4) > 0);
    assert(peer_send(sp[1], 0, 0, 0, 0, 1, conf_resp, 4) > 0);
    s_ds_cb(s_ds, DATA_SOURCE_CALLBACK_READ);
    assert(t->can_send_packet_now(HCI_COMMAND_DATA_PACKET));
    for (int i = 0; i < 2; i++) peer_recv_frame(sp[1], f, sizeof(f)); /* SYNC, CONF */
    peer_sync(sp[1]);
    peer_recv_frame(sp[1], f, sizeof(f));
    assert(memcmp(f + 4, sync_resp, 4) == 0);
    assert(peer_send(sp[1], 0, 0, 0, 0, 1, conf, 4) > 0);
    s_ds_cb(s_ds, DATA_SOURCE_CALLBACK_READ);
    assert(ends(peer_sync, sp[1]));
    assert(t->close() == 0);
    close(sp[0]);
    close(sp[1]);

    /* 13. The reset without a link: a warm reset with each packet number, twice */
    int pt = posix_openpt(O_RDWR | O_NOCTTY);
    assert(pt >= 0 && grantpt(pt) == 0 && unlockpt(pt) == 0);
    int keep = open(ptsname(pt), O_RDWR | O_NOCTTY); /* what was sent stays readable */
    assert(keep >= 0 && hci_transport_bcsp_reset_chip(ptsname(pt), 115200) == 0);
    for (int i = 0; i < 16; i++) {
        n = peer_recv_frame(pt, f, sizeof(f));
        assert(n == 4 + 22 + 2 && (f[0] & 7) == (i & 7) && (f[0] & 0x80) && (f[1] & 0x0F) == 5);
        assert(f[4 + 10] == 0x02 && f[4 + 11] == 0x40);
    }
    assert(hci_transport_bcsp_reset_chip("/nonexistent/tty", 115200) != 0);
    close(keep);
    close(pt);
    puts("PASS test_bt_bcsp");
    return 0;
}
