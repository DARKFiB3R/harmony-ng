/* The two blob implementations linked by a simulated radio. */
#define main original_rf_tests
#define rf_send_frame ir_stub_send
#include "test_rf_blob_rx.c"
#undef main
#undef rf_send_frame
#include "remote_blob.h"
#include <sys/socket.h>
#include <unistd.h>
#include <stdlib.h>
#include <fcntl.h>
#include <stdatomic.h>
#include <time.h>
#include <errno.h>
#include <sys/stat.h>

static int capture_fd = -1;
FILE *__real_fdopen(int, const char *);
FILE *__wrap_fdopen(int fd, const char *mode) {
    struct stat st;
    assert(!fstat(fd, &st) && !st.st_nlink);
    capture_fd = fd;
    return __real_fdopen(fd, mode);
}

static int source = 1;
int __wrap_klogctl(int action, char *buf, int size) {
    assert(source == 3 && action == 3 && size == 1024);
    memcpy(buf, "ring", 4);
    return 4;
}

volatile bool g_is_switching_activity, g_is_syncing_config, g_is_ota_updating;
int g_rf_fd = 7;
time_t g_last_activity_time;
pthread_mutex_t g_sync_lock = PTHREAD_MUTEX_INITIALIZER;
uint64_t g_sync_last_packet_ms;
int g_sync_total, g_sync_chunk_count;
uint8_t g_remote_slot = 2;
static atomic_bool held;
static int mode;
static int requests;
static uint8_t request_id[4];
static atomic_uint delay;
int __real_clock_gettime(clockid_t, struct timespec *);
int __wrap_clock_gettime(clockid_t id, struct timespec *t) {
    int rc = __real_clock_gettime(id, t);
    t->tv_sec += delay;
    return rc;
}
static char fixture[] = "/tmp/hng-diag-test-XXXXXX";
int __real_open(const char *, int, ...);
int __wrap_open(const char *path, int flags, ...) {
    const char *paths[] = {"/data/remote_flightlog.txt", "/tmp/remote_ui.log", "/data/crash.log"};
    assert(source < 3 && !strcmp(path, paths[source]));
    return __real_open(fixture, flags);
}
uint64_t get_monotonic_ms(void) { return ((uint64_t)time(NULL) + delay) * 1000; }
bool remote_held_key_info(uint16_t *a, uint64_t *b, unsigned *c) {
    (void)a;
    (void)b;
    (void)c;
    return held;
}
bool remote_stream_active(void) { return false; }
bool remote_plugin_blob_active(void) { return false; }
void remote_rf_set_power_mode(uint8_t mode) { (void)mode; }
int rf_send_frame(rf_frame_t *f) {
    if (f->msg_type == RF_MSG_DIAG_CONTROL) {
        requests++;
        if (mode == 3)
            memcpy(request_id, f->payload + 2, sizeof request_id);
        else
            remote_diag_request(f->payload);
    } else if (f->msg_type == RF_MSG_ACK)
        remote_blob_note_ack(f);
    else {
        if (mode == 4 && f->msg_type == RF_MSG_BLOB_CHUNK) held = true;
        if (mode == 1 && f->msg_type == RF_MSG_BLOB_CHUNK) f->payload[3] ^= 1;
        if (mode == 2 && f->msg_type == RF_MSG_BLOB_CHUNK) rf_blob_handle_frame(2, f->msg_type, f->seq, 0, f->payload);
        rf_blob_handle_frame(2, f->msg_type, f->seq, RF_FLAG_ACK_REQ, f->payload);
    }
    return 0;
}
static char response[8192];
static char *api(int slot, int op, int kb) {
    int s[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, s) == 0);
    rf_diag_api(s[0], slot, op, source, kb);
    close(s[0]);
    ssize_t n = recv(s[1], response, sizeof(response) - 1, MSG_WAITALL);
    assert(n > 0);
    response[n] = 0;
    close(s[1]);
    return response;
}
static void finish(void) {
    for (int n = 0; n < 3000 && remote_diag_busy(); n++) usleep(1000);
    assert(!remote_diag_busy());
}
int main(void) {
    assert(RF_MSG_DIAG_CONTROL != 0x4F);
    assert((RF_CAP13_DIAG &
            (RF_CAP13_OPEN_PAGE | RF_CAP13_TOUCH_KEYS | RF_CAP13_DEV_GROUPS | RF_CAP13_ACT_SWIPE_ORDER)) == 0);
    assert(RF_CAP13_DIAG == 0x80);
    rf_frame_t frame;
    rf_build_frame(&frame, 2, RF_MSG_DIAG_CONTROL, 1, 0, NULL, 0);
    uint8_t *raw = (uint8_t *)&frame;
    assert(rf_is_valid_frame(raw, 32));
    assert(!rf_is_valid_frame(raw, 31));
    frame.sub_id = RF_SUBID_HUB_ALT;
    assert(rf_is_valid_frame(raw, 32));
    uint8_t compact[30] = {0x12, 0, frame.hdr_flag, RF_MSG_DIAG_CONTROL};
    assert(rf_is_valid_frame(compact, 30));
    assert(!rf_is_valid_frame(compact, 29));
    compact[3] = frame.msg_type = RF_MSG_ACT_SWIPE_ORDER;
    assert(rf_is_valid_frame(compact, 30));
    assert(rf_is_valid_frame(raw, 32));
    compact[3] = frame.msg_type = 0xFF;
    assert(!rf_is_valid_frame(compact, 30));
    assert(!rf_is_valid_frame(raw, 32));
    alarm(15);
    int fd = mkstemp(fixture);
    char data[3073];
    for (int j = 0; j < 3072; j++) data[j] = 'a' + j % 26;
    data[3072] = 0;
    assert(write(fd, data, 3072) == 3072);
    close(fd);
    assert(strstr(api(2, 1, 1), "409"));
    g_remote_versions[1].caps13 = 0x8F;
    assert(strstr(api(2, 1, 65), "400"));
    assert(strstr(api(2, 1, 1), "202"));
    assert(strstr(api(2, 1, 1), "409"));
    rf_diag_heard(2, true);
    rf_diag_tick(true);
    assert(!requests);
    held = true;
    rf_diag_heard(2, false);
    usleep(60000);
    assert(strstr(api(2, 0, 1), "requested"));
    assert(strstr(api(2, 2, 1), "idle"));
    finish(); /* cancel must reach the worker while still held */
    held = false;
    assert(strstr(api(2, 3, 1), "409"));
    for (mode = 0; mode <= 2; mode++) {
        rf_diag_heard(2, false);
        assert(strstr(api(2, 1, 1), "202"));
        rf_diag_tick(false);
        finish();
        assert(strstr(api(1, 3, 1), "409"));
        if (mode == 1)
            assert(strstr(api(2, 0, 1), "failed"));
        else
            assert(!strcmp(strstr(api(2, 3, 1), "\r\n\r\n") + 4, data + 2048));
    }
    for (source = 0; source <= 3; ++source) {
        mode = 0;
        assert(strstr(api(2, 1, 1), "202"));
        rf_diag_heard(2, false);
        finish();
        assert(!strcmp(strstr(api(2, 3, 1), "\r\n\r\n") + 4, source == 3 ? "ring" : data + 2048));
    }
    source = 1;
    delay += 301;
    rf_diag_tick(false);
    assert(strstr(api(2, 3, 1), "409"));
    assert(strstr(api(2, 1, 1), "202"));
    rf_diag_tick(false);
    assert(strstr(api(2, 0, 1), "waiting"));
    delay += 3601;
    rf_diag_tick(false);
    assert(strstr(api(2, 0, 1), "failed"));
    /* A stale START cannot claim the receive slot. A valid START without
     * subsequent data times out and leaves room for another capture. */
    mode = 3;
    rf_diag_heard(2, false);
    assert(strstr(api(2, 1, 1), "202"));
    rf_diag_tick(false);
    uint8_t start[25] = {RF_BLOB_KIND_DIAG_LOG, RF_BLOB_FMT_RAW, 16};
    rf_blob_handle_frame(2, RF_MSG_BLOB_START, 1, 0, start);
    assert(strstr(api(2, 0, 1), "requested"));
    uint8_t old[4];
    memcpy(old, request_id, 4);
    int sent = requests;
    delay += 4;
    rf_diag_heard(2, false);
    assert(requests == sent + 1 && !memcmp(old, request_id, 4));
    delay += 16;
    rf_diag_tick(false);
    assert(strstr(api(2, 0, 1), "waiting"));
    rf_diag_heard(2, false);
    assert(requests == sent + 2 && memcmp(old, request_id, 4));
    memcpy(start + 10, request_id, sizeof request_id);
    start[3] = 5; /* 1296 bytes for a 1 KiB request */
    rf_blob_handle_frame(2, RF_MSG_BLOB_START, 2, 0, start);
    assert(strstr(api(2, 0, 1), "requested"));
    start[3] = 0;
    uint8_t ir[25] = {RF_BLOB_KIND_IR_LEARNED, RF_BLOB_FMT_RAW, 16};
    rf_blob_handle_frame(2, RF_MSG_BLOB_START, 2, 0, ir);
    rf_blob_handle_frame(2, RF_MSG_BLOB_START, 2, 0, start);
    assert(strstr(api(2, 0, 1), "receiving"));
    delay += 21;
    rf_diag_tick(false);
    assert(strstr(api(2, 0, 1), "receiving"));
    delay += 40;
    rf_diag_tick(false);
    assert(strstr(api(2, 0, 1), "failed"));
    assert(strstr(api(2, 3, 1), "409"));
    assert(strstr(api(2, 1, 1), "202"));
    assert(fcntl(capture_fd, F_GETFD) == -1 && errno == EBADF);
    rf_diag_heard(2, false);
    memcpy(start + 10, request_id, 4);
    start[2] = 0;
    start[3] = 2;
    rf_blob_handle_frame(2, RF_MSG_BLOB_START, 2, 0, start);
    for (int i = 0; i < 18; i++) {
        delay += 49;
        rf_diag_tick(false);
        uint8_t chunk[25] = {i, 0, RF_BLOB_CHUNK_BYTES};
        rf_blob_handle_frame(2, RF_MSG_BLOB_CHUNK, 3, 0, chunk);
    }
    assert(strstr(api(2, 0, 1), "receiving"));
    delay += 20;
    rf_diag_tick(false);
    assert(strstr(api(2, 0, 1), "failed"));
    assert(strstr(api(2, 1, 1), "202"));
    g_remote_versions[1].caps13 = 0;
    rf_diag_heard(2, false);
    assert(strstr(api(2, 1, 1), "409"));
    assert(strstr(api(2, 0, 1), "idle"));
    g_remote_versions[1].caps13 = RF_CAP13_DIAG;
    mode = 0;
    g_is_switching_activity = true;
    assert(strstr(api(2, 1, 1), "202"));
    rf_diag_heard(2, false);
    usleep(100000);
    delay += 13;
    usleep(100000);
    assert(remote_diag_busy() && strstr(api(2, 0, 1), "requested"));
    g_is_switching_activity = false;
    finish();
    assert(strstr(api(2, 0, 1), "ready"));
    uint8_t req[] = {1, 1, 1, 0, 0, 0};
    held = true;
    for (int i = 1; i <= 2; i++) {
        req[2] = i;
        remote_diag_request(req);
        assert(remote_diag_busy());
        if (i == 1)
            g_is_ota_updating = true;
        else
            g_is_syncing_config = true;
        finish();
        g_is_ota_updating = g_is_syncing_config = false;
        remote_diag_request(req);
        assert(!remote_diag_busy());
    }
    held = false;
    mode = 4;
    assert(strstr(api(2, 1, 1), "202"));
    rf_diag_heard(2, false);
    for (int i = 0; !held && i < 1000; i++) usleep(1000);
    assert(held);
    assert(!remote_blob_send(RF_BLOB_KIND_IR_LEARNED, RF_BLOB_FMT_RAW, (uint8_t *)"code", 4, NULL));
    finish();
    assert(strstr(api(2, 0, 1), "failed") && !strcmp(s_received, "code"));
    held = false;
    rf_diag_forget(2);
    assert(strstr(api(2, 3, 1), "409"));
    unlink(fixture);
    puts("PASS diagnostic loopback, capability, size, busy, key pause, cancel, tail, integrity, duplicates, slot "
         "isolation, forget");
}
