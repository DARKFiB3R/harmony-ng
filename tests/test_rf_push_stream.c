/* Streamed config push (rf_push_queue.c): a simulated remote that drops frames and takes them
 * only in order must still get every frame once, in order, ending with CONFIG_END complete. */
#include "rf_push_queue.h"
#include "rf_spi.h"
#include "rf_blob.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

volatile bool g_running = true;
uint8_t g_tx_seq;
remote_version_t g_remote_versions[MAX_PAIRED_REMOTES];

uint64_t get_monotonic_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static int s_fail;
#define CHECK(c, m) do { if (c) printf("  PASS %s\n", m); else { printf("  FAIL %s\n", m); s_fail = 1; } } while (0)

/* The simulated remote */
static int s_drop_every;   /* drop every n-th frame sent (0: none) */
static int s_drop_acks;    /* drop every n-th ACK (0: none) */
static int s_sent, s_acks;
static uint16_t s_contig;  /* frames taken in order */
static int s_taken_idx[4096];
static uint8_t s_mode = RF_PM_ACTIVE, s_mode_during = 0;

int rf_set_power_mode(uint8_t mode) { s_mode = mode; return 0; }
bool is_ota_busy(void) { return false; }
static int s_last_clear_total = -1;
int rf_send_frame_acked(rf_frame_t *frame, int timeout_ms) {
    (void)timeout_ms;
    if (frame->msg_type == RF_MSG_CONFIG_END && frame->payload[0] == 0x00) {
        s_last_clear_total = frame->payload[2] | (frame->payload[3] << 8);
    }
    return 0;
}

int rf_send_frame(rf_frame_t *f) {
    s_sent++;
    if (s_mode == RF_PM_TRANSFER) s_mode_during = 1;
    if (!(f->flags & RF_FLAG_STREAM)) return 0;
    if (s_drop_every && s_sent % s_drop_every == 0) return 0; /* lost on the air */
    if ((f->seq & 0x0F) == (s_contig & 0x0F)) {
        s_taken_idx[s_contig] = f->payload[0] | (f->payload[1] << 8);
        s_contig++;
    }
    if (f->flags & RF_FLAG_ACK_REQ) {
        s_acks++;
        if (s_drop_acks && s_acks % s_drop_acks == 0) return 0;
        uint8_t p[25] = {0};
        p[2] = (uint8_t)(s_contig & 0xFF);
        p[3] = (uint8_t)(s_contig >> 8);
        p[4] = RF_PUSH_STREAMED;
        push_note_stream_ack(1, p);
    }
    return 0;
}

/* The push as one blob: the frames come back out of its records */
static bool s_large;
static rf_blob_result_t s_blob_res;
static uint8_t s_blob_status;
static int s_blobs, s_blob_frames;
static bool s_blob_ok;

bool rf_radio_large(void) { return s_large; }

rf_blob_result_t rf_blob_send_buf(const uint8_t *data, size_t len, uint8_t slot, uint8_t kind, uint8_t fmt,
                                  const char *label, uint8_t *status, char *err, size_t err_sz) {
    (void)slot; (void)label; (void)err; (void)err_sz;
    s_blobs++;
    *status = s_blob_status;
    s_blob_ok = kind == RF_BLOB_KIND_CONFIG && fmt == RF_BLOB_FMT_RAW;
    s_blob_frames = 0;
    for (size_t i = 0; i + 2 <= len; i += 2 + data[i + 1], s_blob_frames++) {
        uint8_t p[25] = {0};
        if (data[i + 1] > sizeof(p) || i + 2 + data[i + 1] > len) { s_blob_ok = false; break; }
        memcpy(p, &data[i + 2], data[i + 1]);
        if ((p[0] | (p[1] << 8)) != s_blob_frames) s_blob_ok = false;
    }
    return s_blob_res;
}

static void run_blob(const char *name, rf_blob_result_t res, uint8_t status, int want, bool streamed) {
    printf("[-] %s\n", name);
    s_blob_res = res;
    s_blob_status = status;
    s_drop_every = s_drop_acks = s_sent = s_blobs = 0;
    s_contig = 0;
    push_queue_t q = {0};
    for (int i = 0; i < 300; i++) {
        rf_frame_t f;
        uint8_t p[2] = { (uint8_t)(i & 0xFF), (uint8_t)(i >> 8) };
        rf_build_frame(&f, 1, RF_MSG_DEVICE_CMD_CHUNK, 0, RF_FLAG_ACK_REQ, p, sizeof(p));
        push_queue_add(&q, &f);
    }
    CHECK(push_queue_send(1, 7, &q) == want, "result");
    CHECK(s_blobs == 1 && s_blob_ok && s_blob_frames == 300, "every frame is in the blob, in order");
    CHECK((s_contig == 300) == streamed && (s_sent > 0) == streamed, streamed ? "then streamed" : "nothing streamed");
    free(q.frames);
}

static void run(const char *name, int frames, int drop_every, int drop_acks) {
    printf("[-] %s\n", name);
    s_drop_every = drop_every;
    s_drop_acks = drop_acks;
    s_sent = s_acks = 0;
    s_contig = 0;
    s_mode_during = 0;
    push_queue_t q = {0};
    for (int i = 0; i < frames; i++) {
        rf_frame_t f;
        uint8_t p[2] = { (uint8_t)(i & 0xFF), (uint8_t)(i >> 8) };
        uint8_t type = (i == frames - 1) ? RF_MSG_CONFIG_END : RF_MSG_DEVICE_CMD_CHUNK;
        rf_build_frame(&f, 1, type, 0, RF_FLAG_ACK_REQ, p, sizeof(p));
        push_queue_add(&q, &f);
    }
    int r = push_queue_send(1, 7, &q);
    CHECK(r == frames - 1, "push succeeds and counts the device commands");
    CHECK(s_contig == frames, "the remote took every frame");
    bool order = true;
    for (int i = 0; i < frames; i++) if (s_taken_idx[i] != i) order = false;
    CHECK(order, "in order, each once");
    CHECK(s_mode_during && s_mode == RF_PM_ACTIVE, "TRANSFER mode during the push, ACTIVE after");
    printf("    %d frames, %d sends, %d ACK requests\n", frames, s_sent, s_acks);
    free(q.frames);
}

static void run_chunk_total(void) {
    printf("[-] CONFIG_END clear chunk total matches remote sync_touch_chunk types\n");
    static const uint8_t chunk_types[] = {
        RF_MSG_ACTIVITY_LIST_CHUNK, RF_MSG_ACT_PAGE, RF_MSG_ACT_APP, RF_MSG_DEVICE_LIST_CHUNK,
        RF_MSG_ACT_DEVICES_CHUNK, RF_MSG_BUTTON_ICON, RF_MSG_NAME_TAIL_CHUNK, RF_MSG_DEVICE_CMD_CHUNK,
        RF_MSG_DEVICE_CMD_ICONS, RF_MSG_BUTTON_LIST_CHUNK, RF_MSG_ACT_FLAGS, RF_MSG_TOUCH_KEY_BIND,
        RF_MSG_CONFIRM_KEY, RF_MSG_STEP_LIST_CHUNK, RF_MSG_HA_DEVICE, RF_MSG_HA_TEXT, RF_MSG_DEV_GROUP,
    };
    const int n_chunks = (int)(sizeof(chunk_types) / sizeof(chunk_types[0]));
    s_large = false;
    s_drop_every = s_drop_acks = s_sent = s_acks = 0;
    s_contig = 0;
    s_last_clear_total = -1;
    push_queue_t q = {0};
    for (int i = 0; i < n_chunks; i++) {
        rf_frame_t f;
        uint8_t p[2] = { (uint8_t)(i & 0xFF), (uint8_t)(i >> 8) };
        rf_build_frame(&f, 1, chunk_types[i], 0, RF_FLAG_ACK_REQ, p, sizeof(p));
        push_queue_add(&q, &f);
    }
    /* Non-chunk trailing frames must not be counted in total */
    rf_frame_t f;
    uint8_t sp[2] = { (uint8_t)n_chunks, 0 };
    rf_build_frame(&f, 1, RF_MSG_SETTINGS_PUSH, 0, RF_FLAG_ACK_REQ, sp, sizeof(sp));
    push_queue_add(&q, &f);
    uint8_t ep[2] = { (uint8_t)(n_chunks + 1), 0 };
    rf_build_frame(&f, 1, RF_MSG_CONFIG_END, 0, RF_FLAG_ACK_REQ, ep, sizeof(ep));
    push_queue_add(&q, &f);
    CHECK(push_queue_send(1, 7, &q) == 1, "push succeeds");
    CHECK(s_last_clear_total == n_chunks, "clear total counts all 17 chunk types and excludes settings/end");
    free(q.frames);
}

int main(void) {
    g_remote_versions[0].caps = RF_CAP_STREAM_PUSH | RF_CAP_DEVICE_CMDS;
    run_chunk_total();
    run("no loss", 300, 0, 0);
    run("every 7th frame lost", 300, 7, 0);
    run("every 5th ACK lost", 300, 0, 5);
    run("frames and ACKs lost", 500, 11, 3);
    run("one frame", 1, 0, 0);
    s_large = true;
    run_blob("as a blob", RF_BLOB_SENT, RF_BLOB_OK, 300, false);
    run_blob("a remote without the blob kind", RF_BLOB_REFUSED, RF_BLOB_BAD_KIND, 300, true);
    run_blob("another blob on its way", RF_BLOB_LOCAL, 0, 300, true);
    run_blob("a remote with another blob open", RF_BLOB_REFUSED, RF_BLOB_BUSY, 300, true);
    run_blob("a remote without room for it", RF_BLOB_REFUSED, RF_BLOB_NO_SPACE, 300, true);
    run_blob("a remote that did not complete it", RF_BLOB_REFUSED, RF_BLOB_INSTALL_FAILED, -1, false);
    run_blob("a remote that is gone", RF_BLOB_NO_ANSWER, 0, -1, false);
    if (s_fail) { printf("[-] test_rf_push_stream: FAILED\n"); return 1; }
    printf("[+] test_rf_push_stream: all checks passed\n");
    return 0;
}
