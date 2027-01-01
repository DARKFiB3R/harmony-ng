/*
 * hci_transport_bcsp.c - Userspace CSR BlueCore Serial Protocol (BCSP) transport.
 *
 * Implements SLIP framing (0xC0 / 0xDB), 4-byte BCSP header with checksum,
 * optional 16-bit CCITT CRC, Link Establishment (SYNC/SYNC_RESP/CONF/CONF_RESP),
 * and reliable seq/ack delivery with retransmit timers for HCI CMD/EVT/ACL/SCO.
 */
#define BTSTACK_FILE__ "hci_transport_bcsp.c"

#include "hci_transport_bcsp.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#include "btstack_debug.h"
#include "btstack_defines.h"
#include "btstack_run_loop.h"
#include "hci.h"

#ifndef HCI_INCOMING_PRE_BUFFER_SIZE
#error HCI_INCOMING_PRE_BUFFER_SIZE not defined.
#endif

extern void log_msg(const char *msg);

#define BCSP_SLIP_END     0xC0
#define BCSP_SLIP_ESC     0xDB
#define BCSP_SLIP_ESC_END 0xDC
#define BCSP_SLIP_ESC_ESC 0xDD

#define BCSP_CH_ACK       0
#define BCSP_CH_LE        1
#define BCSP_CH_HCI_CMD   5
#define BCSP_CH_HCI_ACL   6
#define BCSP_CH_HCI_SCO   7

#define BCSP_MAX_PAYLOAD  1032
#define BCSP_TX_RAW_MAX   (2 * (4 + BCSP_MAX_PAYLOAD + 2) + 4)
#define BCSP_RX_FRAME_MAX (4 + BCSP_MAX_PAYLOAD + 2)

#define BCSP_SYNC_MS      250
#define BCSP_RETX_MS      250
#define BCSP_MAX_RETX     12
#define BCSP_MAX_LE_TRIES 20   /* 5 s without a link */

static const uint8_t BCSP_MSG_SYNC[4]      = { 0xDA, 0xDC, 0xED, 0xED };
static const uint8_t BCSP_MSG_SYNC_RESP[4] = { 0xAC, 0xAF, 0xEF, 0xEE };
static const uint8_t BCSP_MSG_CONF[4]      = { 0xAD, 0xEF, 0xAC, 0xED };
static const uint8_t BCSP_MSG_CONF_RESP[4] = { 0xDE, 0xAD, 0xD0, 0xD0 };

typedef enum {
    BCSP_LE_UNINIT = 0,
    BCSP_LE_INIT,
    BCSP_LE_ACTIVE
} bcsp_le_state_t;

static const hci_transport_config_bcsp_t *s_cfg = NULL;
static void (*s_packet_handler)(uint8_t packet_type, uint8_t *packet, uint16_t size) = NULL;
static int s_fd = -1;
static btstack_data_source_t s_ds;
static btstack_timer_source_t s_timer;

static bcsp_le_state_t s_le_state = BCSP_LE_UNINIT;
static uint8_t s_tx_seq = 0;   /* next seq to assign (0..7) */
static uint8_t s_rx_seq = 0;   /* next seq expected from peer (0..7) */
static int s_use_crc = 1;
static int s_le_tries = 0;
static int s_peer_up = 0;      /* the chip finished its own half of the link set-up */

static int s_tx_pending = 0;
static int s_tx_retx = 0;
static uint8_t s_tx_slip[BCSP_TX_RAW_MAX];
static int s_tx_slip_len = 0;
static uint8_t s_tx_ch = 0;
static uint8_t s_tx_payload[BCSP_MAX_PAYLOAD];
static int s_tx_payload_len = 0;
static uint8_t s_tx_seq_sent = 0;

static uint32_t s_err_csum = 0;
static uint32_t s_err_crc = 0;
static uint32_t s_err_eagain = 0;

/* BTstack writes its own headers in front of a packet it was given */
static uint8_t s_rx_mem[HCI_INCOMING_PRE_BUFFER_SIZE + BCSP_RX_FRAME_MAX];
static uint8_t *const s_rx_buf = &s_rx_mem[HCI_INCOMING_PRE_BUFFER_SIZE];
static int s_rx_len = 0;
static int s_rx_esc = 0;
static int s_rx_synced = 0;

static void bcsp_timer_handler(btstack_timer_source_t *ts);

/* The chip lost its links and settings, or does not answer. BTstack cannot go on with it: the
 * process ends, as on a lost hci0 (hci_transport_linux.c), and hub_sup loads the PSKEYs again. */
static void chip_lost(const char *why) {
    char msg[160];
    snprintf(msg, sizeof(msg), "FATAL: BCSP: %s (resends=%d csum=%u crc=%u eagain=%u), exiting",
             why, s_tx_retx, s_err_csum, s_err_crc, s_err_eagain);
    fprintf(stderr, "[hci_transport_bcsp] %s\n", msg);
    log_msg(msg);
    exit(1);
}

uint8_t bcsp_header_checksum(uint8_t h0, uint8_t h1, uint8_t h2) {
    return (uint8_t)(~(h0 + h1 + h2));
}

/* Standard BCSP/H5 reversed CCITT CRC-16 (poly 0x1021 bit-reversed, big-endian wire order) */
static uint16_t bcsp_crc_update(uint16_t crc, uint8_t b) {
    static const uint16_t tbl[16] = {
        0x0000, 0x1081, 0x2102, 0x3183, 0x4204, 0x5285, 0x6306, 0x7387,
        0x8408, 0x9489, 0xa50a, 0xb58b, 0xc60c, 0xd68d, 0xe70e, 0xf78f
    };
    crc = (uint16_t)((crc >> 4) ^ tbl[(crc ^ b) & 0x0F]);
    crc = (uint16_t)((crc >> 4) ^ tbl[(crc ^ (b >> 4)) & 0x0F]);
    return crc;
}

static uint16_t bcsp_bitrev16(uint16_t x) {
    x = (uint16_t)(((x & 0x5555u) << 1) | ((x >> 1) & 0x5555u));
    x = (uint16_t)(((x & 0x3333u) << 2) | ((x >> 2) & 0x3333u));
    x = (uint16_t)(((x & 0x0F0Fu) << 4) | ((x >> 4) & 0x0F0Fu));
    return (uint16_t)((x << 8) | (x >> 8));
}

uint16_t bcsp_crc_ccitt(const uint8_t *data, int len) {
    uint16_t crc = 0xFFFFu;
    for (int i = 0; i < len; i++) crc = bcsp_crc_update(crc, data[i]);
    return bcsp_bitrev16(crc);
}

static int slip_put(uint8_t *dst, int pos, int cap, uint8_t b) {
    if (b == BCSP_SLIP_END) {
        if (pos + 2 > cap) return -1;
        dst[pos++] = BCSP_SLIP_ESC;
        dst[pos++] = BCSP_SLIP_ESC_END;
    } else if (b == BCSP_SLIP_ESC) {
        if (pos + 2 > cap) return -1;
        dst[pos++] = BCSP_SLIP_ESC;
        dst[pos++] = BCSP_SLIP_ESC_ESC;
    } else {
        if (pos + 1 > cap) return -1;
        dst[pos++] = b;
    }
    return pos;
}

static int bcsp_encode_frame(uint8_t *dst, int cap, uint8_t seq, uint8_t ack,
                             int reliable, int use_crc, uint8_t channel,
                             const uint8_t *payload, int len) {
    if (len < 0 || len > BCSP_MAX_PAYLOAD) return -1;
    uint8_t h[4];
    h[0] = (uint8_t)((seq & 7u) | ((ack & 7u) << 3) | (use_crc ? 0x40u : 0u) | (reliable ? 0x80u : 0u));
    h[1] = (uint8_t)((channel & 0x0Fu) | (((uint32_t)len & 0x0Fu) << 4));
    h[2] = (uint8_t)(((uint32_t)len >> 4) & 0xFFu);
    h[3] = bcsp_header_checksum(h[0], h[1], h[2]);

    int pos = 0;
    if (pos >= cap) return -1;
    dst[pos++] = BCSP_SLIP_END;
    for (int i = 0; i < 4; i++) {
        pos = slip_put(dst, pos, cap, h[i]);
        if (pos < 0) return -1;
    }
    for (int i = 0; i < len; i++) {
        pos = slip_put(dst, pos, cap, payload[i]);
        if (pos < 0) return -1;
    }
    if (use_crc) {
        uint16_t crc = 0xFFFFu;
        for (int i = 0; i < 4; i++) crc = bcsp_crc_update(crc, h[i]);
        for (int i = 0; i < len; i++) crc = bcsp_crc_update(crc, payload[i]);
        crc = bcsp_bitrev16(crc);
        pos = slip_put(dst, pos, cap, (uint8_t)(crc >> 8));
        if (pos < 0) return -1;
        pos = slip_put(dst, pos, cap, (uint8_t)(crc & 0xFFu));
        if (pos < 0) return -1;
    }
    if (pos >= cap) return -1;
    dst[pos++] = BCSP_SLIP_END;
    return pos;
}

static void raw_write_all(const uint8_t *buf, int len) {
    if (s_fd < 0 || len <= 0) return;
    int off = 0;
    int retries = 0;
    while (off < len) {
        ssize_t w = write(s_fd, buf + off, (size_t)(len - off));
        if (w <= 0) {
            if (w < 0 && errno == EINTR) continue;
            /* 0: a line discipline that takes nothing now (hci_uart's) */
            if (w == 0 || errno == EAGAIN || errno == EWOULDBLOCK) {
                if (retries++ < 5) {
                    struct pollfd pfd = { .fd = s_fd, .events = POLLOUT, .revents = 0 };
                    (void)poll(&pfd, 1, 20);
                    continue;
                }
                s_err_eagain++;
                if (s_err_eagain <= 5 || (s_err_eagain % 50) == 0) {
                    fprintf(stderr, "[hci_transport_bcsp] write EAGAIN drop (%d/%d bytes, count=%u)\n",
                            off, len, s_err_eagain);
                }
                break;
            }
            fprintf(stderr, "[hci_transport_bcsp] write error: %s\n", strerror(errno));
            break;
        }
        off += (int)w;
        retries = 0;
    }
}

static void send_unreliable(uint8_t channel, const uint8_t *payload, int len) {
    uint8_t frame[128];
    int flen = bcsp_encode_frame(frame, sizeof(frame), 0, s_rx_seq, 0, 0, channel, payload, len);
    if (flen > 0) raw_write_all(frame, flen);
}

static void send_ack_only(void) {
    send_unreliable(BCSP_CH_ACK, NULL, 0);
}

static void schedule_timer(uint32_t ms) {
    btstack_run_loop_remove_timer(&s_timer);
    btstack_run_loop_set_timer(&s_timer, ms);
    btstack_run_loop_set_timer_handler(&s_timer, bcsp_timer_handler);
    btstack_run_loop_add_timer(&s_timer);
}

static void notify_packet_sent(void) {
    if (!s_packet_handler) return;
    uint8_t evt[2] = { HCI_EVENT_TRANSPORT_PACKET_SENT, 0 };
    s_packet_handler(HCI_EVENT_PACKET, evt, sizeof(evt));
}

static void handle_le_msg(const uint8_t *p, int len) {
    if (len < 4) return;
    if (memcmp(p, BCSP_MSG_SYNC, 4) == 0) {
        /* A chip that has just started sends SYNC every 250 ms until it gets the answer, also when
         * our half of the set-up is done already */
        if (s_le_state == BCSP_LE_ACTIVE && s_peer_up) chip_lost("the chip restarted");
        send_unreliable(BCSP_CH_LE, BCSP_MSG_SYNC_RESP, 4);
    } else if (memcmp(p, BCSP_MSG_SYNC_RESP, 4) == 0) {
        if (s_le_state == BCSP_LE_UNINIT) {
            s_le_state = BCSP_LE_INIT;
            send_unreliable(BCSP_CH_LE, BCSP_MSG_CONF, 4);
            schedule_timer(BCSP_SYNC_MS);
        }
    } else if (memcmp(p, BCSP_MSG_CONF, 4) == 0) {
        if (s_le_state != BCSP_LE_UNINIT) {
            s_peer_up = 1; /* CONF: it has our SYNC_RESP */
            send_unreliable(BCSP_CH_LE, BCSP_MSG_CONF_RESP, 4);
        }
    } else if (memcmp(p, BCSP_MSG_CONF_RESP, 4) == 0) {
        if (s_le_state == BCSP_LE_INIT) {
            s_le_state = BCSP_LE_ACTIVE;
            btstack_run_loop_remove_timer(&s_timer);
            fprintf(stderr, "[hci_transport_bcsp] BCSP link ACTIVE (crc=%d)\n", s_use_crc);
            notify_packet_sent();
        }
    }
}

static void handle_complete_frame(const uint8_t *f, int len) {
    if (len < 4) return;
    uint8_t h0 = f[0], h1 = f[1], h2 = f[2], h3 = f[3];
    if (bcsp_header_checksum(h0, h1, h2) != h3) {
        s_err_csum++;
        if (s_err_csum <= 5 || (s_err_csum % 50) == 0) {
            fprintf(stderr, "[hci_transport_bcsp] bad hdr checksum (len=%d, count=%u)\n", len, s_err_csum);
        }
        return;
    }

    uint8_t seq = h0 & 7u;
    uint8_t ack = (h0 >> 3) & 7u;
    int dic = (h0 >> 6) & 1;
    int reliable = (h0 >> 7) & 1;
    uint8_t ch = h1 & 0x0Fu;
    int plen = ((int)(h1 >> 4) & 0x0Fu) | ((int)h2 << 4);
    int expect = 4 + plen + (dic ? 2 : 0);
    if (plen < 0 || plen > BCSP_MAX_PAYLOAD || len != expect) return;

    if (dic) {
        uint16_t crc = 0xFFFFu;
        for (int i = 0; i < 4 + plen; i++) crc = bcsp_crc_update(crc, f[i]);
        crc = bcsp_bitrev16(crc);
        uint16_t wire = (uint16_t)(((uint16_t)f[4 + plen] << 8) | f[4 + plen + 1]);
        if (crc != wire) {
            s_err_crc++;
            if (s_err_crc <= 5 || (s_err_crc % 50) == 0) {
                fprintf(stderr, "[hci_transport_bcsp] bad CRC (ch=%u len=%d count=%u)\n", ch, plen, s_err_crc);
            }
            return;
        }
    }

    /* Check peer ACK for our in-flight reliable frame */
    if (s_tx_pending && ack == (uint8_t)((s_tx_seq_sent + 1u) & 7u)) {
        s_tx_pending = 0;
        s_tx_retx = 0;
        btstack_run_loop_remove_timer(&s_timer);
        notify_packet_sent();
    }

    const uint8_t *payload = f + 4;
    if (ch == BCSP_CH_ACK && plen == 0) return;
    if (ch == BCSP_CH_LE) {
        handle_le_msg(payload, plen);
        return;
    }

    if (reliable) {
        s_peer_up = 1;
        if (seq != s_rx_seq) {
            /* Duplicate or out-of-order: re-ACK what we expect */
            send_ack_only();
            return;
        }
        s_rx_seq = (uint8_t)((s_rx_seq + 1u) & 7u);
        send_ack_only();
    }

    if (!s_packet_handler) return;
    if (ch == BCSP_CH_HCI_CMD) {
        s_packet_handler(HCI_EVENT_PACKET, (uint8_t *)payload, (uint16_t)plen);
    } else if (ch == BCSP_CH_HCI_ACL) {
        s_packet_handler(HCI_ACL_DATA_PACKET, (uint8_t *)payload, (uint16_t)plen);
    } else if (ch == BCSP_CH_HCI_SCO) {
        s_packet_handler(HCI_SCO_DATA_PACKET, (uint8_t *)payload, (uint16_t)plen);
    }
}

static void bcsp_feed_byte(uint8_t b) {
    if (b == BCSP_SLIP_END) {
        if (s_rx_synced && s_rx_len >= 4) {
            handle_complete_frame(s_rx_buf, s_rx_len);
        }
        s_rx_len = 0;
        s_rx_esc = 0;
        s_rx_synced = 1;
        return;
    }
    if (!s_rx_synced) return;
    if (s_rx_esc) {
        s_rx_esc = 0;
        if (b == BCSP_SLIP_ESC_END) b = BCSP_SLIP_END;
        else if (b == BCSP_SLIP_ESC_ESC) b = BCSP_SLIP_ESC;
        else {
            s_rx_len = 0;
            s_rx_synced = 0;
            return;
        }
    } else if (b == BCSP_SLIP_ESC) {
        s_rx_esc = 1;
        return;
    }
    if (s_rx_len < BCSP_RX_FRAME_MAX) {
        s_rx_buf[s_rx_len++] = b;
    } else {
        s_rx_len = 0;
        s_rx_synced = 0;
    }
}

static void bcsp_timer_handler(btstack_timer_source_t *ts) {
    (void)ts;
    if (s_le_state != BCSP_LE_ACTIVE && ++s_le_tries > BCSP_MAX_LE_TRIES) chip_lost("the chip does not answer");
    if (s_le_state == BCSP_LE_UNINIT) {
        send_unreliable(BCSP_CH_LE, BCSP_MSG_SYNC, 4);
        schedule_timer(BCSP_SYNC_MS);
    } else if (s_le_state == BCSP_LE_INIT) {
        send_unreliable(BCSP_CH_LE, BCSP_MSG_CONF, 4);
        schedule_timer(BCSP_SYNC_MS);
    } else if (s_tx_pending) {
        if (++s_tx_retx > BCSP_MAX_RETX) chip_lost("no ACK");
        /* Re-encode with the latest s_rx_seq so the peer always sees our freshest ACK */
        int flen = bcsp_encode_frame(s_tx_slip, sizeof(s_tx_slip), s_tx_seq_sent, s_rx_seq,
                                     1, s_use_crc, s_tx_ch, s_tx_payload, s_tx_payload_len);
        if (flen > 0) s_tx_slip_len = flen;
        raw_write_all(s_tx_slip, s_tx_slip_len);
        schedule_timer(BCSP_RETX_MS);
    }
}

static void bcsp_process(btstack_data_source_t *ds, btstack_data_source_callback_type_t cb) {
    (void)ds;
    if (cb != DATA_SOURCE_CALLBACK_READ || s_fd < 0) return;
    uint8_t buf[256];
    ssize_t n = read(s_fd, buf, sizeof(buf));
    if (n <= 0) {
        if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) return;
        if (n == 0) return; /* VMIN 0: nothing there */
        fprintf(stderr, "[hci_transport_bcsp] UART read error: %s\n", strerror(errno));
        chip_lost("the UART is gone");
    }
    for (ssize_t i = 0; i < n; i++) bcsp_feed_byte(buf[i]);
}

static speed_t baud_to_speed(uint32_t baud) {
    switch (baud) {
        case 9600:   return B9600;
        case 19200:  return B19200;
        case 38400:  return B38400;
        case 57600:  return B57600;
        case 230400: return B230400;
        case 460800: return B460800;
        case 921600: return B921600;
        default:     return B115200;
    }
}

static int bcsp_configure_tty(int fd, uint32_t baud) {
    struct termios tio;
    int ldisc = N_TTY; /* not the one a hciattach left */
    (void)ioctl(fd, TIOCSETD, &ldisc);
    if (tcgetattr(fd, &tio) != 0) return -1;
    cfmakeraw(&tio);
    /* CSR8811 BCSP requires 8E1 (8 data bits, even parity, 1 stop bit) */
    tio.c_cflag &= ~(CSIZE | CSTOPB | PARODD | CRTSCTS);
    tio.c_cflag |= (CS8 | PARENB | CLOCAL | CREAD);
    tio.c_cc[VMIN] = 0;
    tio.c_cc[VTIME] = 0;
    speed_t spd = baud_to_speed(baud);
    cfsetispeed(&tio, spd);
    cfsetospeed(&tio, spd);
    return tcsetattr(fd, TCSANOW, &tio);
}

int hci_transport_bcsp_reset_chip(const char *dev, uint32_t baud) {
    /* BCCMD SETREQ, 9 words, variable 0x4002: warm reset (the chip does not answer it) */
    static const uint8_t warm_reset[22] = { 0x00, 0xFC, 19, 0xC2, 0x02, 0x00, 0x09, 0x00, 0x12, 0x47, 0x02, 0x40 };
    uint8_t frame[64];
    int fd = open(dev, O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (fd < 0) return -1;
    int rc = bcsp_configure_tty(fd, baud);
    /* twice: a chip that sleeps loses the first bytes, which wake it up */
    for (int i = 0; rc == 0 && i < 16; i++) {
        int n = bcsp_encode_frame(frame, sizeof(frame), (uint8_t)(i & 7), 0, 1, 1, BCSP_CH_HCI_CMD,
                                  warm_reset, sizeof(warm_reset));
        if (write(fd, frame, (size_t)n) != n) rc = -1;
    }
    (void)tcdrain(fd);
    close(fd);
    usleep(400000); /* it sends its first SYNC after 0.3 s */
    return rc;
}

static void bcsp_init(const void *config) {
    s_cfg = (const hci_transport_config_bcsp_t *)config;
    s_use_crc = (s_cfg && s_cfg->use_crc >= 0) ? (s_cfg->use_crc != 0) : 1;
}

static int bcsp_open(void) {
    if (!s_cfg) return -1;
    if (s_cfg->preopened_fd >= 0) {
        s_fd = s_cfg->preopened_fd;
        int fl = fcntl(s_fd, F_GETFL, 0);
        if (fl >= 0) fcntl(s_fd, F_SETFL, fl | O_NONBLOCK);
    } else {
        const char *dev = s_cfg->device_path ? s_cfg->device_path : "/dev/ttyS0";
        s_fd = open(dev, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
        if (s_fd < 0) {
            fprintf(stderr, "[hci_transport_bcsp] open(%s) failed: %s\n", dev, strerror(errno));
            return -1;
        }
        uint32_t baud = s_cfg->baudrate ? s_cfg->baudrate : 115200;
        if (bcsp_configure_tty(s_fd, baud) != 0) {
            fprintf(stderr, "[hci_transport_bcsp] tcsetattr(%s) failed: %s\n", dev, strerror(errno));
            close(s_fd);
            s_fd = -1;
            return -1;
        }
    }

    s_le_state = BCSP_LE_UNINIT;
    s_tx_seq = 0;
    s_rx_seq = 0;
    s_tx_pending = 0;
    s_le_tries = 0;
    s_peer_up = 0;
    s_rx_len = 0;
    s_rx_esc = 0;
    s_rx_synced = 0;

    btstack_run_loop_set_data_source_fd(&s_ds, s_fd);
    btstack_run_loop_set_data_source_handler(&s_ds, bcsp_process);
    btstack_run_loop_add_data_source(&s_ds);
    btstack_run_loop_enable_data_source_callbacks(&s_ds, DATA_SOURCE_CALLBACK_READ);

    send_unreliable(BCSP_CH_LE, BCSP_MSG_SYNC, 4);
    schedule_timer(BCSP_SYNC_MS);
    return 0;
}

static int bcsp_close(void) {
    btstack_run_loop_remove_timer(&s_timer);
    if (s_fd >= 0) {
        btstack_run_loop_remove_data_source(&s_ds);
        if (!s_cfg || s_cfg->preopened_fd < 0) close(s_fd);
        s_fd = -1;
    }
    s_le_state = BCSP_LE_UNINIT;
    s_tx_pending = 0;
    return 0;
}

static void bcsp_register_packet_handler(void (*handler)(uint8_t packet_type, uint8_t *packet, uint16_t size)) {
    s_packet_handler = handler;
}

static int bcsp_can_send_packet_now(uint8_t packet_type) {
    (void)packet_type;
    return s_le_state == BCSP_LE_ACTIVE && !s_tx_pending;
}

static int bcsp_send_packet(uint8_t packet_type, uint8_t *packet, int size) {
    if (s_le_state != BCSP_LE_ACTIVE || s_tx_pending) return -1;
    uint8_t ch;
    switch (packet_type) {
        case HCI_COMMAND_DATA_PACKET: ch = BCSP_CH_HCI_CMD; break;
        case HCI_ACL_DATA_PACKET:     ch = BCSP_CH_HCI_ACL; break;
        case HCI_SCO_DATA_PACKET:     ch = BCSP_CH_HCI_SCO; break;
        default: return -1;
    }
    if (size < 0 || size > BCSP_MAX_PAYLOAD) return -1;
    uint8_t seq = s_tx_seq;
    s_tx_ch = ch;
    s_tx_payload_len = size;
    if (size > 0) memcpy(s_tx_payload, packet, (size_t)size);
    int flen = bcsp_encode_frame(s_tx_slip, sizeof(s_tx_slip), seq, s_rx_seq, 1, s_use_crc, ch, packet, size);
    if (flen < 0) return -1;
    s_tx_slip_len = flen;
    s_tx_seq_sent = seq;
    s_tx_seq = (uint8_t)((s_tx_seq + 1u) & 7u);
    s_tx_pending = 1;
    s_tx_retx = 0;
    raw_write_all(s_tx_slip, s_tx_slip_len);
    schedule_timer(BCSP_RETX_MS);
    return 0;
}

static int bcsp_set_baudrate(uint32_t baudrate) {
    if (s_fd < 0 || (s_cfg && s_cfg->preopened_fd >= 0)) return 0;
    return bcsp_configure_tty(s_fd, baudrate);
}

static void bcsp_reset_link(void) {
    s_le_state = BCSP_LE_UNINIT;
    s_tx_seq = 0;
    s_rx_seq = 0;
    s_tx_pending = 0;
    s_tx_retx = 0;
    s_le_tries = 0;
    s_peer_up = 0;
    send_unreliable(BCSP_CH_LE, BCSP_MSG_SYNC, 4);
    schedule_timer(BCSP_SYNC_MS);
}

static const hci_transport_t s_bcsp_transport = {
    .name = "BCSP",
    .init = bcsp_init,
    .open = bcsp_open,
    .close = bcsp_close,
    .register_packet_handler = bcsp_register_packet_handler,
    .can_send_packet_now = bcsp_can_send_packet_now,
    .send_packet = bcsp_send_packet,
    .set_baudrate = bcsp_set_baudrate,
    .reset_link = bcsp_reset_link,
    .set_sco_config = NULL,
};

const hci_transport_t *hci_transport_bcsp_instance(void) {
    return &s_bcsp_transport;
}
