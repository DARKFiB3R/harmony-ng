/* The windowed sender (rf_send_windowed) against a radio with the CC2544's queue: it must never
 * overflow the queue (a refused frame costs a rewind), recover from a lost frame, count past
 * 65535 chunks (transfers above 1.7 MB), fall back to the fixed pace with a radio that does
 * not report deliveries, and leave the fixed pace when the reports only came late. Large frames:
 * as they come, over a loss, and small ones for a remote whose radio has none, also in a slot that
 * took large ones before (a late ACK of the large try does not count); large ones again after 10 minutes. Two frames in one report, and one
 * delivery report for several frames, with a radio that has them. Runs the real hub_rf sources
 * (main renamed), /dev/rfspi is a socket pair. */
#undef main
#include <linux/hidraw.h>
#include <sys/ioctl.h>
#include <pthread.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include "rf_ota.h"
#include "rf_spi.h"
#include "rf_state.h"

#define RADIO_QUEUE 7
#define PAIR_QUEUE  32 /* the dongle that takes two frames per report */
static int s_fd = -1;
static volatile int s_reports = 1;
static volatile int s_few; /* without s_reports: this many reports, then none again */
static volatile uint32_t s_total, s_contig, s_lose, s_refused, s_bad;
static int s_failures;
#define CHECK(cond, ...) do { if (!(cond)) { printf("  [FAIL] " __VA_ARGS__); printf("\n"); s_failures++; } } while (0)

/* the clock, which the test can set ahead */
static volatile uint64_t s_ahead_ms;
/* hub_rf's clock and its waits of 1 ms and more follow the radio thread: when a busy machine stops
 * that thread no time passes, else the sender would go on into a full queue */
static volatile uint64_t s_clock_us = 1000000;
int __real_usleep(useconds_t us);
uint64_t __wrap_get_monotonic_ms(void) { return s_clock_us / 1000 + s_ahead_ms; }
int __wrap_usleep(useconds_t us) {
    uint64_t until = s_clock_us + us;
    if (us < 1000) return __real_usleep(us);
    while (s_clock_us < until) __real_usleep(300);
    return 0;
}

/* the report descriptor of a dongle with report 0x13 */
static volatile int s_pairs;
static uint8_t s_pair[58];
static volatile uint32_t s_pairs_got, s_unreported;
int __wrap_ioctl(int fd, unsigned long req, void *arg) {
    static const uint8_t d[] = { 0x05, 0x01, 0x85, 0x13, 0x09, 0x13 };
    (void)fd;
    if (req == HIDIOCGRDESCSIZE) *(int *)arg = sizeof(d);
    else if (req == HIDIOCGRDESC) memcpy(((struct hidraw_report_descriptor *)arg)->value, d, sizeof(d));
    else return -1;
    return 0;
}

static volatile uint32_t s_late; /* the count of a large try's ACK that comes in the small transfer */
static void deliver(const uint8_t *q, bool last) {
    if (s_late && s_contig == 10) {
        rf_frame_t ack;
        rf_build_ack(&ack, q[1], 0, 0);
        rf_put_contig(ack.payload, s_late);
        ack.payload[4] = RF_OTA_WINDOWED;
        rf_mark_data_ack(ack.payload, RF_LARGE_DATA_BYTES);
        s_late = 0;
        ota_note_chunk_ack(q[1], ack.payload);
    }
    uint8_t r[32] = {0x20, q[1], 0x42};
    if (s_pairs) { /* one report for up to 8 frames, their number in it */
        if (++s_unreported < 8 && !last) goto taken;
        r[4] = (uint8_t)s_unreported;
        s_unreported = 0;
    }
    if (s_reports || (s_few && s_contig > 100 && s_few-- > 0)) send(s_fd, r, sizeof(r), 0);
taken:;
    uint32_t idx = (s_contig & ~0xFFFu) | (q[2] & 0x0F) | (uint32_t)q[3] << 4;
    if (idx > s_contig + 2048 && idx >= 0x1000) idx -= 0x1000;
    else if (idx + 2048 < s_contig) idx += 0x1000;
    if (s_lose && idx == s_lose) { s_lose = 0; return; } /* taken by the radio, never read */
    if (idx == s_contig) {
        uint32_t v;
        memcpy(&v, &q[4], 4);
        if (v != idx) s_bad++;
        s_contig++;
    }
    if (q[2] & RF_OTA_HDR_ACK) {
        rf_frame_t ack;
        rf_build_ack(&ack, q[1], q[2] & 0x0F, 0);
        rf_put_contig(ack.payload, s_contig);
        ack.payload[4] = RF_OTA_WINDOWED;
        uint8_t a[32] = {0x20, q[1], 0x12, q[1], (uint8_t)(0x40 | (q[2] & 0x0F)), RF_MSG_ACK, RF_FLAG_IS_ACK};
        memcpy(&a[7], ack.payload, sizeof(ack.payload));
        send(s_fd, a, sizeof(a), 0);
    }
}

static void *radio(void *arg) {
    (void)arg;
    static uint8_t q[PAIR_QUEUE][30];
    int n = 0;
    for (uint64_t last = 0;;) {
        struct timespec t;
        clock_gettime(CLOCK_MONOTONIC, &t);
        uint64_t now = (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000;
        if (last) s_clock_us += now - last < 5000 ? now - last : 5000;
        last = now;
        uint8_t b[64];
        ssize_t r;
        while ((r = recv(s_fd, b, sizeof(b), MSG_DONTWAIT)) > 0) {
            if (b[0] == 0x13 && r == 58) {
                memcpy(s_pair, b, sizeof(s_pair));
                s_pairs_got++;
                if (n + 2 > PAIR_QUEUE) { s_refused++; continue; }
                memcpy(q[n++], b, 30);
                q[n][0] = 0x12;
                q[n][1] = b[1];
                memcpy(&q[n++][2], &b[30], 28);
                continue;
            }
            if (r < 30 || b[0] != 0x12) continue;
            if (n == (s_pairs ? PAIR_QUEUE : RADIO_QUEUE)) {
                uint8_t nak[7] = {0x10, 1, 0x8F, 0x12, b[3], 0x05, 0};
                send(s_fd, nak, sizeof(nak), 0);
                s_refused++;
            } else memcpy(q[n++], b, 30);
        }
        if (r == 0) return NULL;
        if (n) {
            uint8_t f[30];
            memcpy(f, q[0], 30);
            memmove(q[0], q[1], (size_t)(--n) * 30);
            deliver(f, n == 0);
        }
        __real_usleep(s_reports ? 20 : 1000);
    }
}

/* the dongle's bulk channel (the linker sends hub_rf's calls here) */
static int s_large, s_large_dead, s_large_tries;
static volatile uint32_t s_large_got;
static bool have[70001]; /* kept over a gap, as the remote does */
bool __wrap_rf_radio_large(void) { return s_large; }
int __wrap_rf_send_ota_large(uint8_t slot, uint32_t idx, bool ack_req, const uint8_t *data, size_t len) {
    if (s_large_dead) {
        s_large_tries++;
        return idx < 40; /* fills up, nobody takes it */
    }
    if (s_lose && idx == s_lose) { s_lose = 0; return 1; }
    uint32_t v;
    memcpy(&v, data, 4);
    if (v != idx || len > RF_LARGE_DATA_BYTES) s_bad++;
    s_large_got += !have[idx];
    have[idx] = true;
    while (have[s_contig]) s_contig++;
    if (ack_req) {
        rf_frame_t ack;
        rf_build_ack(&ack, 1, idx & 0x0F, 0);
        rf_put_contig(ack.payload, s_contig);
        ack.payload[4] = RF_OTA_WINDOWED;
        rf_mark_data_ack(ack.payload, RF_LARGE_DATA_BYTES);
        ota_note_chunk_ack(slot, ack.payload);
    }
    return 1;
}

static uint8_t s_slot = 1;
static bool transfer(uint32_t chunks) {
    FILE *f = tmpfile();
    uint8_t c[RF_LARGE_DATA_BYTES] = {0}, start[25] = {0};
    size_t bytes = s_large && !s_large_dead ? RF_LARGE_DATA_BYTES : RF_OTA_DATA_BYTES;
    if (s_large) rf_put_large_resume(start, 0);
    for (uint32_t i = 0; i < chunks; i++) { memcpy(c, &i, 4); fwrite(c, 1, bytes, f); }
    char err[128] = "";
    s_contig = 0; s_refused = 0; s_bad = 0;
    bool ok = rf_send_windowed(f, s_slot, start, chunks * (uint32_t)bytes, NULL, "test", err, sizeof(err));
    if (!ok) printf("  %s\n", err);
    fclose(f);
    return ok;
}

static void *reports_later(void *arg) {
    (void)arg;
    usleep(150000); /* after the sender's 100 ms without a report */
    s_reports = 1;
    return NULL;
}

static double now_s(void) { return (double)s_clock_us / 1e6; }

int main(void) {
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sv)) return 1;
    g_rf_fd = sv[0];
    s_fd = sv[1];
    pthread_t a, b;
    pthread_create(&a, NULL, radio, NULL);
    pthread_create(&b, NULL, rx_worker, NULL);

    s_large = s_large_dead = 1;
    s_late = 160;
    CHECK(transfer(400) && s_contig == 400 && !s_large_got, "no small frames for a radio without large ones, or a late ACK of the large try counted");
    CHECK(!s_late, "the late ACK was not sent");
    /* no large ones again before 10 minutes: each try costs 2 s */
    s_large_tries = 0;
    CHECK(transfer(400) && !s_large_tries, "large frames tried again at once");
    /* but at once after the remote's next version report: a changed radio restarts remote_ui */
    rf_ota_remote_heard(s_slot);
    CHECK(transfer(400) && s_large_tries, "large frames not tried again after a version report");
    s_large_tries = 0;
    s_ahead_ms += 10 * 60 * 1000 + 1000;
    CHECK(transfer(400) && s_large_tries, "large frames not tried again after 10 minutes");
    s_large = 0;
    s_lose = 5000;
    CHECK(transfer(70000), "70000 chunks did not arrive");
    CHECK(s_contig == 70000 && !s_bad, "remote has %u chunks, %u wrong", s_contig, s_bad);
    CHECK(s_refused == 0, "%u frames refused by the full radio queue", s_refused);
    s_reports = 0;
    CHECK(transfer(400), "a radio without delivery reports: no fixed pace");
    CHECK(s_refused == 0, "fixed pace: %u frames refused", s_refused);
    /* the first report after 150 ms: 3000 chunks at the fixed 3 ms would take 9 s */
    pthread_t c;
    pthread_create(&c, NULL, reports_later, NULL);
    double t0 = now_s();
    CHECK(transfer(3000), "reports from 150 ms on: did not arrive");
    double el = now_s() - t0;
    pthread_join(c, NULL);
    CHECK(el < 7.0, "reports from 150 ms on: %.1f s, still at the fixed pace", el);

    /* three reports in the middle, then none (refused frames count as reports too): the fixed pace
     * must come back, without it 6 frames go out per 100 ms (6.6 s) */
    s_reports = 0;
    s_few = 3;
    t0 = now_s();
    CHECK(transfer(400), "a few reports, then none: did not arrive");
    el = now_s() - t0;
    CHECK(s_few == 0 && el < 5.0, "a few reports, then none: %.1f s, not back at the fixed pace", el);

    s_slot = 2; /* slot 1 gets no new try for a while */
    s_large = 1;
    s_large_dead = 0;
    bool arrived = true;
    uint64_t took = 900;
    for (int go = 0; go < 5 && arrived && took >= 900; go++) { /* a busy machine takes longer now and then */
        memset(have, 0, sizeof(have));
        s_large_got = 0;
        s_lose = 5000;
        took = get_monotonic_ms();
        arrived = transfer(70000);
        took = get_monotonic_ms() - took;
    }
    CHECK(arrived, "70000 large chunks did not arrive");
    CHECK(took < 900, "a lost large chunk waited for the timeout");
    CHECK(s_large_got == 70000 && !s_bad, "large: %u chunks, %u wrong", s_large_got, s_bad);

    /* the same slot, now a remote whose radio takes no large frames */
    s_large_dead = 1;
    CHECK(transfer(400) && s_contig == 400, "large frames worked before, now they do not: no small ones");
    s_large = 0;

    /* two frames in one report */
    setenv("RF_SPI_DEV", "/dev/null", 1);
    CHECK(rf_spi_open() == 0 && rf_radio_pairs(), "report 0x13 not found in the descriptor");
    close(g_rf_fd);
    g_rf_fd = sv[0];
    s_pairs = s_reports = 1;
    uint8_t two[2 * RF_OTA_DATA_BYTES];
    for (size_t i = 0; i < sizeof(two); i++) two[i] = (uint8_t)(i + 1);
    s_contig = 0;
    rf_send_ota_data_pair(1, 0x12F, false, true, two, sizeof(two) - 1);
    for (int i = 0; i < 100 && !s_pairs_got; i++) usleep(2000);
    two[sizeof(two) - 1] = 0; /* a short last chunk */
    bool pair_ok = s_pair[2] == (RF_OTA_HDR_DATA | 0x0F) && s_pair[3] == 0x12 &&
                   s_pair[30] == (RF_OTA_HDR_DATA | RF_OTA_HDR_ACK) && s_pair[31] == 0x13 &&
                   memcmp(&s_pair[4], two, RF_OTA_DATA_BYTES) == 0 &&
                   memcmp(&s_pair[32], &two[RF_OTA_DATA_BYTES], RF_OTA_DATA_BYTES) == 0;
    CHECK(pair_ok, "a pair: chunks 0x12F and 0x130 expected, headers %02X %02X and %02X %02X", s_pair[2], s_pair[3],
          s_pair[30], s_pair[31]);
    if (pair_ok) {
        t0 = now_s();
        s_pairs_got = 0;
        CHECK(transfer(10001) && s_contig == 10001 && !s_bad, "pairs: %u chunks, %u wrong", s_contig, s_bad);
        el = now_s() - t0;
        CHECK(s_pairs_got > 4000 && !s_refused, "%u pairs, %u refused", s_pairs_got, s_refused);
        CHECK(el < 6, "pairs: %.1f s, the reports for several frames do not free the queue", el);
    }

    printf(s_failures ? "test_rf_window: %d FAILED\n" : "test_rf_window: OK\n", s_failures);
    fflush(stdout);
    _exit(s_failures != 0);
}
