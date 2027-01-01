/* The remote's blob receiver (remote_blob.c): chunks of both sizes in any order, repeated and lost, a
 * transfer cut in the middle and resumed, and chunks of the other size after a resume give the file sent. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "remote_blob.h"
#include "remote_state.h"
#include "sha256.h"

#define SIZE 300001u
static uint8_t s_data[SIZE], s_file[SIZE];
static rf_frame_t s_ack;
static int s_installed;
static uint64_t s_now = 1000;

volatile bool g_running = true, g_is_ota_updating;
volatile bool g_is_switching_activity, g_is_syncing_config;
bool remote_held_key_info(uint16_t *a,uint64_t *b,unsigned *c) { (void)a;(void)b;(void)c; return false; }
pthread_mutex_t g_sync_lock = PTHREAD_MUTEX_INITIALIZER;
uint64_t g_sync_last_packet_ms;
int g_sync_chunk_count;
int g_sync_total;
static bool s_stream_on, s_plugin_on;
static uint8_t s_pm = RF_PM_ACTIVE;
uint8_t g_remote_slot = 1, g_tx_seq;
int g_rf_fd = -1;
time_t g_last_activity_time;
uint64_t get_monotonic_ms(void) { return s_now; }
bool remote_stream_active(void) { return s_stream_on; }
bool remote_plugin_blob_active(void) { return s_plugin_on; }
void remote_rf_set_power_mode(uint8_t mode) { s_pm = mode; }
int rf_send_frame(rf_frame_t *f) { s_ack = *f; return 0; }

static uint32_t s_held_seen;
static uint8_t accept_any(uint8_t fmt, uint32_t size, uint32_t crc) {
    (void)fmt; (void)size; (void)crc;
    s_held_seen = remote_blob_held();
    return RF_BLOB_OK;
}
static uint8_t install(const char *path, uint8_t *detail) {
    (void)detail;
    FILE *f = fopen(path, "rb");
    assert(f && fread(s_file, 1, SIZE, f) == SIZE && fgetc(f) == EOF);
    fclose(f);
    s_installed++;
    return RF_BLOB_OK;
}

static uint8_t s_start_kind = 0x77;
static void start(void) {
    uint8_t p[10] = { s_start_kind, RF_BLOB_FMT_RAW };
    uint32_t size = SIZE, crc = rf_crc32(s_data, SIZE);
    memcpy(&p[2], &size, 4);
    memcpy(&p[6], &crc, 4);
    rf_frame_t f;
    rf_build_frame(&f, 1, RF_MSG_BLOB_START, 1, RF_FLAG_ACK_REQ, p, sizeof(p));
    assert(remote_blob_handle_frame(&f) && s_ack.payload[1] == RF_BLOB_OK && s_ack.payload[9] == RF_LARGE_DATA_BYTES);
}

static void chunk(uint32_t idx, uint32_t bytes, bool ack) {
    uint8_t d[2 + RF_LARGE_DATA_BYTES] = { (uint8_t)(RF_OTA_HDR_DATA | (idx & 0x0F) | (ack ? RF_OTA_HDR_ACK : 0)), (uint8_t)(idx >> 4) };
    uint32_t off = idx * bytes;
    memcpy(&d[2], &s_data[off], SIZE - off < bytes ? SIZE - off : bytes);
    assert(remote_blob_data(d, (uint16_t)bytes));
}

/* go-back-N over a window sent in a shuffled order, a tenth of it lost; stops after stop chunks */
static uint32_t transfer(uint32_t from, uint32_t bytes, uint32_t stop) {
    uint32_t tot = (SIZE + bytes - 1) / bytes;
    while (from < tot && from < stop) {
        uint32_t n = tot - from < 600 ? tot - from : 600, order[600];
        for (uint32_t i = 0; i < n; i++) order[i] = from + i;
        for (uint32_t i = n; i > 1; i--) {
            uint32_t j = (uint32_t)rand() % i, t = order[i - 1];
            order[i - 1] = order[j];
            order[j] = t;
        }
        for (uint32_t i = 0; i < n; i++)
            if (rand() % 10 != 0 || i + 1 == n) chunk(order[i], bytes, i + 1 == n);
        from = rf_get_contig(s_ack.payload);
    }
    return from;
}

static void end(void) {
    uint8_t p[21] = { 1 };
    sha256_ctx_t c;
    uint8_t dg[32];
    sha256_init(&c);
    sha256_update(&c, s_data, SIZE);
    sha256_final(dg, &c);
    memcpy(&p[1], dg, 20);
    rf_frame_t f;
    rf_build_frame(&f, 1, RF_MSG_BLOB_END, 2, RF_FLAG_ACK_REQ, p, sizeof(p));
    assert(remote_blob_handle_frame(&f) && s_ack.payload[1] == RF_BLOB_OK && !remote_blob_active());
    assert(memcmp(s_file, s_data, SIZE) == 0);
}

int main(void) {
    static char path[] = "/tmp/test_remote_blob.XXXXXX";
    close(mkstemp(path));
    remote_blob_kind_t k = { .kind = 0x77, .path = path, .accept = accept_any, .install = install };
    remote_blob_register(&k);
    for (uint32_t i = 0; i < SIZE; i++) s_data[i] = (uint8_t)(rand() >> 3);
    static const uint32_t sizes[] = { RF_LARGE_DATA_BYTES, RF_OTA_DATA_BYTES };
    for (int s = 0; s < 2; s++) {
        start();
        assert(s_held_seen == 0);
        transfer(0, sizes[s], UINT32_MAX);
        end();
        /* cut by silence, resumed */
        start();
        uint32_t had = transfer(0, sizes[s], 2000);
        s_now += 60000;
        remote_blob_tick(s_now);
        assert(!remote_blob_active());
        start();
        uint32_t resume = s ? rf_get_resume(s_ack.payload) : rf_get_large_resume(s_ack.payload);
        assert(s_held_seen == had * sizes[s]);
        assert(resume == had && (s ? rf_get_large_resume(s_ack.payload) : rf_get_resume(s_ack.payload)) == 0);
        transfer(resume, sizes[s], UINT32_MAX);
        end();
        /* cut, then the other size */
        start();
        transfer(0, sizes[s], 1000);
        transfer(0, sizes[!s], UINT32_MAX);
        end();
    }
    assert(s_installed == 6 && access(path, F_OK) != 0);

    /* the last missing chunk is answered at once, without a request */
    const uint32_t bytes = RF_LARGE_DATA_BYTES, tot = (SIZE + bytes - 1) / bytes;
    start();
    for (uint32_t i = 0; i < tot; i++)
        if (i != tot - 3) chunk(i, bytes, false);
    memset(&s_ack, 0, sizeof(s_ack));
    chunk(tot - 3, bytes, false);
    assert(rf_is_data_ack(s_ack.payload) && s_ack.payload[14] == bytes && rf_get_contig(s_ack.payload) == tot);
    end();

    /* a chunk more than 64 KB ahead would overwrite one that is not in the file yet: not taken */
    start();
    const uint32_t far = 65536 / bytes + 2;
    chunk(far, bytes, false);
    for (uint32_t i = 0; i < far; i++) chunk(i, bytes, i + 1 == far);
    assert(rf_get_contig(s_ack.payload) == far);
    transfer(far, bytes, UINT32_MAX);
    end();

    /* 1 s after the last blob of a stream the radio leaves the transfer mode, but not while a streamed
     * push or a plugin package goes on */
    k.stream = true;
    for (int other = 0; other < 3; other++) {
        start();
        transfer(0, bytes, UINT32_MAX);
        end();
        assert(s_pm == RF_PM_TRANSFER);
        s_stream_on = other == 1;
        s_plugin_on = other == 2;
        remote_blob_tick(s_now += 900);
        assert(s_pm == RF_PM_TRANSFER);
        remote_blob_tick(s_now += 200);
        assert(s_pm == (other ? RF_PM_TRANSFER : RF_PM_ACTIVE));
        s_stream_on = s_plugin_on = false;
    }

    /* a config push stays alive while its blob comes (the main loop gives up after 15 s without) */
    static char cfg_path[] = "/tmp/test_remote_blob_cfg.XXXXXX";
    close(mkstemp(cfg_path));
    remote_blob_kind_t cfg = { .kind = RF_BLOB_KIND_CONFIG, .path = cfg_path, .accept = accept_any, .install = install };
    remote_blob_register(&cfg);
    s_start_kind = RF_BLOB_KIND_CONFIG;
    g_sync_total = 100;
    g_sync_chunk_count = 0;
    start();
    s_now += 5000;
    chunk(0, bytes, false);
    assert(g_sync_last_packet_ms == s_now);
    transfer(1, bytes, UINT32_MAX);
    assert(g_sync_chunk_count == g_sync_total - 1);
    end();

    /* A closed partial system bundle is removed after 15 minutes */
    const char *sys_path = "/tmp/test_remote_blob_sys.bin";
    unlink(sys_path);
    static const remote_blob_kind_t sys_kind = { RF_BLOB_KIND_SYSTEM, "/tmp/test_remote_blob_sys.bin", accept_any, install, true };
    remote_blob_register(&sys_kind);
    uint8_t p[10] = { RF_BLOB_KIND_SYSTEM, RF_BLOB_FMT_TAR };
    uint32_t size = SIZE, crc = rf_crc32(s_data, SIZE);
    memcpy(&p[2], &size, 4);
    memcpy(&p[6], &crc, 4);
    rf_frame_t sf;
    rf_build_frame(&sf, 1, RF_MSG_BLOB_START, 2, RF_FLAG_ACK_REQ, p, sizeof(p));
    assert(remote_blob_handle_frame(&sf) && s_ack.payload[1] == RF_BLOB_OK);
    transfer(0, RF_LARGE_DATA_BYTES, 100);
    s_now += 25000;
    remote_blob_tick(s_now); /* closed, kept for resume */
    assert(!remote_blob_active() && access(sys_path, F_OK) == 0);
    s_now += 15u * 60u * 1000u + 1000u;
    remote_blob_tick(s_now); /* expired, removed */
    assert(access(sys_path, F_OK) != 0);

    printf("[+] test_remote_blob: any order, losses, resume, both sizes, stream/plugin guard, system TTL\n");
    return 0;
}
