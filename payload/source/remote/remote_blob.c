/* Blob transfer over RF, the remote's side: remote_blob.h. The receiver is the one of the remote
 * plugin packages (remote_plugin.c of plan-remote-plugins.md), for any kind. */
#define _GNU_SOURCE
#include "remote_blob.h"
#include "remote_rf.h"
#include "remote_rf_ota.h"
#include "remote_rf_sync.h"
#include "remote_plugin.h"
#include "remote_state.h"
#include "mono_cond.h"
#include "../sha256.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define BLOB_IDLE_MS   20000 /* a blob with no data this long is closed (kept for a resume) */
#define BLOB_RESUME_TTL_MS (15u * 60u * 1000u) /* drop a partial system bundle kept in /tmp after 15 min */
#define BLOB_KINDS_MAX 8
#define BLOB_STREAM_MS 1000

static const remote_blob_kind_t *s_kinds[BLOB_KINDS_MAX];
static int s_kind_count;

void remote_blob_register(const remote_blob_kind_t *k) {
    if (!k || s_kind_count >= BLOB_KINDS_MAX) return;
    for (int i = 0; i < s_kind_count; i++)
        if (s_kinds[i]->kind == k->kind) return;
    s_kinds[s_kind_count++] = k;
}

static const remote_blob_kind_t *kind_get(uint8_t kind) {
    for (int i = 0; i < s_kind_count; i++)
        if (s_kinds[i]->kind == kind) return s_kinds[i];
    return NULL;
}

/* ---------------------------------------------------------------- the receiver */

#define BLOB_MAX_CHUNKS ((RF_BLOB_MAX_BYTES + RF_BLOB_CHUNK_BYTES - 1) / RF_BLOB_CHUNK_BYTES)
static uint8_t s_bitmap[(BLOB_MAX_CHUNKS + 7) / 8];
static struct {
    bool open;          /* between an accepted BLOB_START and its END (or the idle close) */
    bool resumable;     /* the bitmap and file belong to kind/size/crc below */
    const remote_blob_kind_t *k;
    uint8_t fmt;
    uint32_t size, crc;
    uint16_t chunk_bytes; /* 0 until the first data frame */
    uint32_t chunks;
    uint32_t contig;    /* every chunk below it is in */
    uint64_t last_ms;
    FILE *file;
    uint32_t base;      /* every byte below it is in file */
} s_blob;

/* The bytes from s_blob.base on, by their offset modulo its size. Chunks come out of order where the radio
 * lost some, and a write to flash for each would hold up the RF thread: the file gets whole blocks, in
 * order. Larger than what a Hub sends ahead (640 chunks of 59 bytes). */
#define BLOB_HOLD  65536u
#define BLOB_BLOCK 4096u
static uint8_t s_hold[BLOB_HOLD];

/* The answer to the last BLOB_END, for a repeated one (its ACK was lost while installing) */
static uint64_t s_stream_ms; /* a stream's last blob ended then, the radio is still in the transfer mode */
static uint8_t s_end_status = RF_BLOB_BAD_DIGEST, s_end_detail;

bool remote_blob_active(void) {
    return s_blob.open;
}

bool remote_blob_streaming(void) {
    return s_blob.open || s_stream_ms;
}

static bool chunk_have(uint32_t i) {
    return i < BLOB_MAX_CHUNKS && (s_bitmap[i / 8] & (1u << (i % 8)));
}

static void chunk_mark(uint32_t i) {
    if (i < BLOB_MAX_CHUNKS) s_bitmap[i / 8] |= (uint8_t)(1u << (i % 8));
}

static uint32_t blob_contig(void) {
    while (s_blob.contig < s_blob.chunks && chunk_have(s_blob.contig)) s_blob.contig++;
    return s_blob.contig;
}

/* Writes what has no gap before it: whole blocks, or with all everything */
static bool blob_flush(bool all) {
    uint32_t end = blob_contig() * s_blob.chunk_bytes;
    if (end > s_blob.size) end = s_blob.size;
    while (s_blob.file && s_blob.base < end) {
        uint32_t n = BLOB_BLOCK - s_blob.base % BLOB_BLOCK;
        if (n > end - s_blob.base) {
            if (!all) break;
            n = end - s_blob.base;
        }
        if (pwrite(fileno(s_blob.file), &s_hold[s_blob.base % BLOB_HOLD], n, (off_t)s_blob.base) != (ssize_t)n) return false;
        s_blob.base += n;
    }
    return s_blob.file != NULL;
}

static void blob_close(bool keep_for_resume) {
    if (keep_for_resume && s_blob.file) {
        blob_flush(true);
        /* what came ahead of a gap is not in the file: it comes again */
        for (uint32_t i = blob_contig(); i < s_blob.chunks; i++) s_bitmap[i / 8] &= (uint8_t)~(1u << (i % 8));
        s_blob.contig = 0;
    }
    if (s_blob.file) fclose(s_blob.file);
    s_blob.file = NULL;
    if (s_blob.open && !g_is_ota_updating) {
        if (s_blob.k->stream) s_stream_ms = get_monotonic_ms();
        else remote_rf_set_power_mode(RF_PM_ACTIVE);
    }
    s_blob.open = false;
    if (!keep_for_resume) {
        if (s_blob.k) unlink(s_blob.k->path);
        s_blob.resumable = false;
    }
}

/* The first data frame settles the chunk size; data of the other kind starts the blob over */
static bool blob_chunk_size(uint16_t bytes) {
    if (s_blob.chunk_bytes == bytes) return true;
    if (s_blob.chunk_bytes != 0) {
        printf("[*] Blob: %u-byte chunks after %u-byte ones, starting over\n", bytes, s_blob.chunk_bytes);
        memset(s_bitmap, 0, sizeof(s_bitmap));
    }
    s_blob.chunk_bytes = bytes;
    s_blob.chunks = (s_blob.size + bytes - 1) / bytes;
    s_blob.contig = 0;
    s_blob.base = 0;
    return s_blob.chunks <= BLOB_MAX_CHUNKS;
}

static void send_ack(uint8_t seq, uint8_t status, uint8_t detail, bool with_contig, bool windowed) {
    rf_frame_t ack;
    rf_build_ack(&ack, g_remote_slot, seq, status);
    if (with_contig) {
        uint32_t c = blob_contig();
        rf_put_contig(ack.payload, c);
        ack.payload[4] = RF_OTA_WINDOWED;
        if (windowed) rf_mark_data_ack(ack.payload, s_blob.chunk_bytes);
    } else {
        ack.payload[2] = detail;
    }
    rf_send_frame(&ack);
}

static bool blob_write(uint32_t idx, const uint8_t *data, uint32_t len) {
    uint32_t off = idx * s_blob.chunk_bytes;
    if (off >= s_blob.size) return false;
    if (len > s_blob.size - off) len = s_blob.size - off;
    if (!s_blob.file || off + len > s_blob.base + BLOB_HOLD) return false;
    if (off >= s_blob.base) /* else in the file already */
        for (uint32_t i = 0; i < len; i++) s_hold[(off + i) % BLOB_HOLD] = data[i];
    chunk_mark(idx);
    s_blob.last_ms = get_monotonic_ms();
    g_last_activity_time = time(NULL); /* a transfer keeps the remote awake */
    if (s_blob.k && s_blob.k->kind == RF_BLOB_KIND_CONFIG) {
        pthread_mutex_lock(&g_sync_lock);
        g_sync_last_packet_ms = s_blob.last_ms;
        if (s_blob.chunks > 0 && g_sync_total > 0) {
            int est = (int)((uint64_t)blob_contig() * (uint64_t)g_sync_total / s_blob.chunks);
            if (est >= g_sync_total) est = g_sync_total - 1;
            if (est > g_sync_chunk_count) g_sync_chunk_count = est;
        }
        pthread_mutex_unlock(&g_sync_lock);
    }
    return blob_flush(false);
}

bool remote_blob_data(const uint8_t *d, uint16_t bytes) {
    if (!s_blob.open) return false;
    if (!blob_chunk_size(bytes)) return true;
    /* 12-bit index completed from the chunk expected next, as handle_ota_data_frame() */
    uint32_t idx12 = (uint32_t)(d[0] & 0x0F) | ((uint32_t)d[1] << 4);
    uint32_t expect = blob_contig();
    uint32_t idx = (expect & ~0xFFFu) | idx12;
    if (idx + 2048 < expect) idx += 0x1000;
    else if (idx > expect + 2048 && idx >= 0x1000) idx -= 0x1000;
    if (idx < s_blob.chunks) blob_write(idx, &d[2], bytes);
    /* complete: said at once, the frame that asked for the last ACK may have come before this one */
    if ((d[0] & RF_OTA_HDR_ACK) || (expect < s_blob.chunks && blob_contig() == s_blob.chunks)) send_ack(d[0] & 0x0F, 0x00, 0, true, true);
    return true;
}

static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* A START comes in on the radio's thread, remote_blob_tick() runs in the main loop: between open and last_ms
 * it saw 20 s without data now and then, closed the new blob, and the Hub waited until it gave up */
static pthread_mutex_t s_start_lock = PTHREAD_MUTEX_INITIALIZER;

static uint32_t s_held;
uint32_t remote_blob_held(void) {
    return s_held;
}

static uint8_t blob_start(const rf_frame_t *f) {
    uint8_t fmt = f->payload[1];
    uint32_t size = le32(&f->payload[2]), crc = le32(&f->payload[6]);
    const remote_blob_kind_t *k = kind_get(f->payload[0]);
    if (!k) return RF_BLOB_BAD_KIND;
    if (g_is_ota_updating) return RF_BLOB_BUSY;
    if (size == 0 || size > RF_BLOB_MAX_BYTES) return RF_BLOB_TOO_LARGE;
    bool same = s_blob.resumable && s_blob.k == k && s_blob.size == size && s_blob.crc == crc;
    /* a resume is checked again (external power, an unconfirmed system, the room for the rest) */
    s_held = same ? blob_contig() * s_blob.chunk_bytes : 0;
    if (s_held > size) s_held = size;
    uint8_t st = k->accept(fmt, size, crc);
    if (st != RF_BLOB_OK) return st;
    if (!same) {
        blob_close(false);
        memset(s_bitmap, 0, sizeof(s_bitmap));
        memset(&s_blob, 0, sizeof(s_blob));
        s_blob.k = k;
        s_blob.fmt = fmt;
        s_blob.size = size;
        s_blob.crc = crc;
        s_blob.file = fopen(k->path, "w+b");
    } else if (!s_blob.file) {
        s_blob.file = fopen(k->path, "r+b");
        if (!s_blob.file) {
            memset(s_bitmap, 0, sizeof(s_bitmap));
            s_blob.chunk_bytes = 0;
            s_blob.base = 0;
            s_blob.file = fopen(k->path, "w+b");
        }
    }
    if (!s_blob.file) return RF_BLOB_NO_SPACE;
    s_blob.open = true;
    s_blob.resumable = true;
    s_blob.contig = 0;
    s_blob.last_ms = get_monotonic_ms();
    if (!s_stream_ms) remote_rf_set_power_mode(RF_PM_TRANSFER); /* the radio fetches the Hub's queued frames by itself */
    s_stream_ms = 0;
    if (!k->stream)
        printf("[*] Blob kind %u from the Hub: %u bytes, CRC32 %08X%s\n", (unsigned)k->kind, size, crc,
               same ? ", resuming" : "");
    return RF_BLOB_OK;
}

static bool blob_digest_ok(const uint8_t *want20) {
    FILE *f = fopen(s_blob.k->path, "rb");
    if (!f) return false;
    sha256_ctx_t ctx;
    sha256_init(&ctx);
    uint8_t buf[4096];
    size_t n, total = 0;
    uint32_t crc = 0xFFFFFFFFu;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
        sha256_update(&ctx, buf, n);
        for (size_t i = 0; i < n; i++) {
            crc ^= buf[i];
            for (int j = 0; j < 8; j++) crc = (crc >> 1) ^ ((crc & 1) ? 0xEDB88320u : 0u);
        }
        total += n;
    }
    fclose(f);
    uint8_t digest[32];
    sha256_final(digest, &ctx);
    return total == s_blob.size && ~crc == s_blob.crc && memcmp(digest, want20, 20) == 0;
}

bool remote_blob_handle_frame(const rf_frame_t *f) {
    switch (f->msg_type) {
        case RF_MSG_BLOB_START: {
            pthread_mutex_lock(&s_start_lock);
            uint8_t st = blob_start(f);
            pthread_mutex_unlock(&s_start_lock);
            rf_frame_t ack;
            rf_build_ack(&ack, g_remote_slot, f->seq, st);
            if (st == RF_BLOB_OK) {
                ack.payload[4] = RF_OTA_WINDOWED;
                uint32_t resume = s_blob.chunk_bytes == RF_OTA_DATA_BYTES ? blob_contig() : 0;
                rf_put_resume(ack.payload, resume);
                rf_put_large_resume(ack.payload, s_blob.chunk_bytes == RF_LARGE_DATA_BYTES ? blob_contig() : 0);
                /* stop-and-wait senders read the 22-byte chunk to resume from in [2..3] */
                uint32_t resume22 = s_blob.chunk_bytes == RF_BLOB_CHUNK_BYTES ? blob_contig() : 0;
                ack.payload[2] = (uint8_t)(resume22 & 0xFF);
                ack.payload[3] = (uint8_t)(resume22 >> 8);
            }
            rf_send_frame(&ack);
            return true;
        }
        case RF_MSG_BLOB_CHUNK: {
            if (!s_blob.open) {
                if (f->flags & RF_FLAG_ACK_REQ) send_ack(f->seq, RF_BLOB_BUSY, 0, false, false);
                return true;
            }
            uint32_t idx = (uint32_t)f->payload[0] | (uint32_t)f->payload[1] << 8;
            uint8_t len = f->payload[2];
            bool ok = blob_chunk_size(RF_BLOB_CHUNK_BYTES) && len <= RF_BLOB_CHUNK_BYTES && idx < s_blob.chunks &&
                      blob_write(idx, &f->payload[3], len);
            if (f->flags & RF_FLAG_ACK_REQ) send_ack(f->seq, ok ? 0x00 : RF_BLOB_INSTALL_FAILED, 0, ok, false);
            return true;
        }
        case RF_MSG_BLOB_END: {
            /* A repeated END after the install (its ACK was lost): the blob is closed and gone */
            if (!s_blob.open) {
                if (f->flags & RF_FLAG_ACK_REQ) send_ack(f->seq, s_end_status, s_end_detail, false, false);
                return true;
            }
            uint8_t status = RF_BLOB_OK, detail = 0;
            if (f->payload[0] != 1 || !blob_flush(true) || blob_contig() < s_blob.chunks || !blob_digest_ok(&f->payload[1])) {
                status = RF_BLOB_BAD_DIGEST;
                printf("[-] Blob kind %u: %u of %u chunks, digest check failed\n", (unsigned)s_blob.k->kind,
                       blob_contig(), s_blob.chunks);
                blob_close(blob_contig() < s_blob.chunks); /* keep a partial one for the resume */
            } else {
                if (s_blob.file) fclose(s_blob.file);
                s_blob.file = NULL;
                status = s_blob.k->install(s_blob.k->path, &detail);
                if (status != RF_BLOB_OK)
                    printf("[-] Blob kind %u not installed (status %u, %u)\n", (unsigned)s_blob.k->kind, status, detail);
                /* taken off the cradle before the end: the whole file waits for the next START */
                blob_close(status == RF_BLOB_NO_POWER);
            }
            s_end_status = status;
            s_end_detail = detail;
            if (f->flags & RF_FLAG_ACK_REQ) send_ack(f->seq, status, detail, false, false);
            return true;
        }
        default:
            return false;
    }
}

void remote_blob_tick(uint64_t now_ms) {
    if (pthread_mutex_trylock(&s_start_lock) != 0) return; /* a blob starts: the next tick sees it */
    if (s_stream_ms && !s_blob.open && ms_since(now_ms, s_stream_ms) > BLOB_STREAM_MS) {
        s_stream_ms = 0;
        if (!g_is_ota_updating && !remote_stream_active() && !remote_plugin_blob_active())
            remote_rf_set_power_mode(RF_PM_ACTIVE);
    }
    if (s_blob.open && ms_since(now_ms, s_blob.last_ms) > BLOB_IDLE_MS) {
        printf("[*] Blob kind %u: no data for %d s, closed (kept for a resume)\n", (unsigned)s_blob.k->kind,
               BLOB_IDLE_MS / 1000);
        blob_close(true);
    } else if (!s_blob.open && s_blob.resumable && s_blob.k && s_blob.k->kind == RF_BLOB_KIND_SYSTEM &&
               ms_since(now_ms, s_blob.last_ms) > BLOB_RESUME_TTL_MS) {
        printf("[*] Blob kind %u: partial bundle expired after %u min, removed\n",
               (unsigned)s_blob.k->kind, (unsigned)(BLOB_RESUME_TTL_MS / 60000u));
        blob_close(false);
    }
    pthread_mutex_unlock(&s_start_lock);
}

/* ---------------------------------------------------------------- remote -> Hub */

static pthread_mutex_t s_send_lock = PTHREAD_MUTEX_INITIALIZER; /* one blob to the Hub at a time */
static pthread_mutex_t s_ack_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_ack_cv;
static pthread_once_t s_ack_once = PTHREAD_ONCE_INIT;
static uint8_t s_ack_seq;
static int s_ack_waiting, s_ack_got;
static uint8_t s_ack_status;

static void ack_cv_init(void) {
    mono_cond_init(&s_ack_cv);
}

void remote_blob_note_ack(const rf_frame_t *f) {
    pthread_mutex_lock(&s_ack_lock);
    if (s_ack_waiting && ((f->payload[0] ^ s_ack_seq) & 0x0F) == 0) { /* a frame carries 4 bits of it */
        s_ack_got = 1;
        s_ack_status = f->payload[1];
        pthread_cond_signal(&s_ack_cv);
    }
    pthread_mutex_unlock(&s_ack_lock);
}

#include "remote_diag.inc"

/* Sends f and waits for the Hub's ACK: 0 with its status in *status */
static int send_acked(rf_frame_t *f, int timeout_ms, int tries, uint8_t *status, bool diag) {
    for (int t = 0; t < tries && g_running; t++) {
        if (diag && !diag_yield()) return -1;
        pthread_mutex_lock(&s_ack_lock);
        s_ack_seq = f->seq;
        s_ack_got = 0;
        s_ack_waiting = 1;
        pthread_mutex_unlock(&s_ack_lock);
        rf_send_frame(f);
        pthread_mutex_lock(&s_ack_lock);
        struct timespec dl = mono_deadline(timeout_ms);
        while (!s_ack_got) {
            if (pthread_cond_timedwait(&s_ack_cv, &s_ack_lock, &dl) == ETIMEDOUT) break;
        }
        int got = s_ack_got;
        s_ack_waiting = 0;
        if (got && status) *status = s_ack_status;
        pthread_mutex_unlock(&s_ack_lock);
        if (got) return 0;
    }
    return -1;
}

int remote_blob_send(uint8_t kind, uint8_t fmt, const uint8_t *data, size_t len, uint8_t *status) {
    uint8_t scratch;
    if (!status) status = &scratch;
    *status = 0xFF;
    if (!data || len == 0 || len > 65536 || g_rf_fd < 0) return -1;
    pthread_once(&s_ack_once, ack_cv_init);
    /* Never queue a learned code behind a multi-minute log. */
    if (kind == RF_BLOB_KIND_IR_LEARNED) {
        pthread_mutex_lock(&diag_lock);
        if (diag_id) diag_cancelled = true;
        pthread_mutex_unlock(&diag_lock);
    }
    pthread_mutex_lock(&s_send_lock);
    uint32_t crc = rf_crc32(data, len);
    uint8_t digest[32];
    sha256_ctx_t ctx;
    sha256_init(&ctx);
    sha256_update(&ctx, data, len);
    sha256_final(digest, &ctx);

    uint8_t p[25] = { 0 };
    p[0] = kind;
    p[1] = fmt;
    for (int i = 0; i < 4; i++) {
        p[2 + i] = (uint8_t)((uint32_t)len >> (8 * i));
        p[6 + i] = (uint8_t)(crc >> (8 * i));
    }
    rf_frame_t f;
    int rc = -1;
    bool diag = kind == RF_BLOB_KIND_DIAG_LOG;
    if (diag) {
        for (int i = 0; i < 4; i++) p[10 + i] = (uint8_t)(diag_id >> (8 * i));
    }
    rf_build_frame(&f, g_remote_slot, RF_MSG_BLOB_START, ++g_tx_seq, RF_FLAG_ACK_REQ, p, diag ? 14 : 10);
    if (send_acked(&f, 500, 4, status, diag) != 0 || *status != RF_BLOB_OK) goto out;
    uint32_t chunks = (uint32_t)((len + RF_BLOB_CHUNK_BYTES - 1) / RF_BLOB_CHUNK_BYTES);
    for (uint32_t c = 0; c < chunks; c++) {
        size_t off = (size_t)c * RF_BLOB_CHUNK_BYTES;
        size_t k = len - off < RF_BLOB_CHUNK_BYTES ? len - off : RF_BLOB_CHUNK_BYTES;
        memset(p, 0, sizeof(p));
        p[0] = (uint8_t)(c & 0xFF);
        p[1] = (uint8_t)(c >> 8);
        p[2] = (uint8_t)k;
        memcpy(&p[3], data + off, k);
        rf_build_frame(&f, g_remote_slot, RF_MSG_BLOB_CHUNK, ++g_tx_seq, RF_FLAG_ACK_REQ, p, 3 + k);
        if (send_acked(&f, 500, 6, status, diag) != 0 || *status != RF_BLOB_OK) goto out;
    }
    memset(p, 0, sizeof(p));
    p[0] = 0x01; /* SHA-256, first 20 bytes */
    memcpy(&p[1], digest, 20);
    rf_build_frame(&f, g_remote_slot, RF_MSG_BLOB_END, ++g_tx_seq, RF_FLAG_ACK_REQ, p, 21);
    if (send_acked(&f, 2500, 3, status, diag) != 0 || *status != RF_BLOB_OK) goto out;
    rc = 0;
out:
    pthread_mutex_unlock(&s_send_lock);
    return rc;
}
