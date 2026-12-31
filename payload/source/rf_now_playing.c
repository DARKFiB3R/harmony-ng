#define _GNU_SOURCE
#include "rf_now_playing.h"
#include "media_control.h"
#include "rf_blob.h"
#include "rf_config_push.h"
#include "rf_keymap.h"
#include "rf_plugin.h"
#include "rf_spi.h"
#include "rf_sync.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

/* ---- Pure helpers ---- */

size_t rf_np_utf8_cut(const char *src, size_t max_bytes) {
    if (!src || max_bytes == 0) return 0;
    size_t n = strlen(src);
    if (n <= max_bytes) return n;
    n = max_bytes;
    while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80) n--;
    return n;
}

static int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

int rf_np_parse_hex8(const char *hex, uint8_t out[8]) {
    if (!hex || strlen(hex) != 16) return 0;
    for (int i = 0; i < 8; i++) {
        int hi = hex_nibble(hex[i * 2]);
        int lo = hex_nibble(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0) return 0;
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return 1;
}

static void copy_utf8(char *dst, size_t dst_sz, const char *src, size_t max_bytes) {
    if (!dst || dst_sz == 0) return;
    dst[0] = '\0';
    if (!src) return;
    if (max_bytes >= dst_sz) max_bytes = dst_sz - 1;
    size_t n = rf_np_utf8_cut(src, max_bytes);
    if (n) memcpy(dst, src, n);
    dst[n] = '\0';
}

static void put_u24_le(uint8_t *p, uint32_t v) {
    if (v > RF_NP_NO_TIME) v = RF_NP_NO_TIME;
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
}

int rf_np_parse_snapshot(const cJSON *root, uint64_t now_ms, rf_np_state_t *out) {
    if (!out) return 0;
    memset(out, 0, sizeof(*out));
    out->base_mono_ms = now_ms;
    if (!cJSON_IsObject(root)) return 0;

    const char *act = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "activity"));
    if (act && act[0]) copy_utf8(out->activity, sizeof(out->activity), act, sizeof(out->activity) - 1);

    const char *dev = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "device"));
    const cJSON *st = cJSON_GetObjectItemCaseSensitive(root, "state");
    if (!dev || !dev[0] || !cJSON_IsObject(st)) return 1;

    const char *playing = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(st, "playing"));
    if (!playing) return 1;
    if (strcmp(playing, "playing") == 0) out->state = RF_NP_PLAYING;
    else if (strcmp(playing, "paused") == 0) out->state = RF_NP_PAUSED;
    else return 1;

    out->has_session = 1;
    copy_utf8(out->device, sizeof(out->device), dev, sizeof(out->device) - 1);
    snprintf(out->dev_short, sizeof(out->dev_short), "%.*s", RF_NP_ID_LEN, dev);

    const char *title = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(st, "title"));
    const char *artist = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(st, "artist"));
    const char *app = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(st, "app"));
    copy_utf8(out->title, sizeof(out->title), title, RF_NP_TEXT_MAX);
    copy_utf8(out->artist, sizeof(out->artist), artist, RF_NP_TEXT_MAX);
    copy_utf8(out->app, sizeof(out->app), app, RF_NP_APP_MAX);

    const char *rep = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(st, "repeat"));
    if (rep) {
        if (strcmp(rep, "off") == 0) out->repeat = RF_NP_REPEAT_OFF;
        else if (strcmp(rep, "one") == 0) out->repeat = RF_NP_REPEAT_ONE;
        else if (strcmp(rep, "all") == 0) out->repeat = RF_NP_REPEAT_ALL;
    }

    const cJSON *sh = cJSON_GetObjectItemCaseSensitive(st, "shuffle");
    if (cJSON_IsBool(sh)) {
        out->flags |= RF_NP_F_SHUFFLE_KNOWN;
        if (cJSON_IsTrue(sh)) out->flags |= RF_NP_F_SHUFFLE_ON;
    }

    const cJSON *vol = cJSON_GetObjectItemCaseSensitive(st, "volume");
    if (cJSON_IsNumber(vol) && vol->valuedouble >= 0.0 && vol->valuedouble <= 1.0) {
        out->flags |= RF_NP_F_VOLUME;
        out->volume = (uint8_t)(vol->valuedouble * 100.0 + 0.5);
        if (out->volume > 100) out->volume = 100;
    }
    const cJSON *muted = cJSON_GetObjectItemCaseSensitive(st, "muted");
    if (cJSON_IsBool(muted) && cJSON_IsTrue(muted)) out->flags |= RF_NP_F_MUTED;

    const cJSON *pos = cJSON_GetObjectItemCaseSensitive(root, "position");
    if (cJSON_IsNumber(pos) && pos->valuedouble >= 0.0) {
        out->flags |= RF_NP_F_ELAPSED;
        out->elapsed = (uint32_t)(pos->valuedouble > (double)RF_NP_NO_TIME ? RF_NP_NO_TIME : pos->valuedouble);
    } else {
        const cJSON *el = cJSON_GetObjectItemCaseSensitive(st, "elapsed");
        if (cJSON_IsNumber(el) && el->valuedouble >= 0.0) {
            out->flags |= RF_NP_F_ELAPSED;
            out->elapsed = (uint32_t)(el->valuedouble > (double)RF_NP_NO_TIME ? RF_NP_NO_TIME : el->valuedouble);
        }
    }

    const cJSON *dur = cJSON_GetObjectItemCaseSensitive(st, "duration");
    if (cJSON_IsNumber(dur) && dur->valuedouble >= 0.0) {
        out->flags |= RF_NP_F_DURATION;
        out->duration = (uint32_t)(dur->valuedouble > (double)RF_NP_NO_TIME ? RF_NP_NO_TIME : dur->valuedouble);
    }

    const cJSON *ctls = cJSON_GetObjectItemCaseSensitive(st, "controls");
    if (cJSON_IsArray(ctls)) {
        const cJSON *it = NULL;
        cJSON_ArrayForEach(it, ctls) {
            int c = media_control_from_name(cJSON_GetStringValue(it));
            if (c >= 0 && c < 16) out->controls |= (uint16_t)(1u << c);
        }
    }

    const char *ch = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(st, "coverHash"));
    if (ch && rf_np_parse_hex8(ch, out->cover_bytes)) {
        out->flags |= RF_NP_F_COVER;
        memcpy(out->cover_hex, ch, 17);
    }
    return 1;
}

uint32_t rf_np_extrapolate(const rf_np_state_t *st, uint64_t now_ms) {
    if (!st || !(st->flags & RF_NP_F_ELAPSED)) return 0;
    uint32_t e = st->elapsed;
    if (st->state == RF_NP_PLAYING && now_ms > st->base_mono_ms) {
        uint64_t add = (now_ms - st->base_mono_ms) / 1000ULL;
        if (add > RF_NP_NO_TIME - e) e = RF_NP_NO_TIME;
        else e += (uint32_t)add;
    }
    if ((st->flags & RF_NP_F_DURATION) && e > st->duration) e = st->duration;
    return e;
}

int rf_np_same_track(const rf_np_state_t *a, const rf_np_state_t *b) {
    if (!a || !b) return 0;
    return strcmp(a->device, b->device) == 0 &&
           strcmp(a->title, b->title) == 0 &&
           strcmp(a->artist, b->artist) == 0 &&
           strcmp(a->app, b->app) == 0;
}

int rf_np_time_only_diff(const rf_np_state_t *a, const rf_np_state_t *b, int include_vol) {
    if (!a || !b || !a->has_session || !b->has_session) return 0;
    if (!rf_np_same_track(a, b)) return 0;
    if (a->controls != b->controls) return 0;
    if ((a->flags & RF_NP_F_COVER) != (b->flags & RF_NP_F_COVER)) return 0;
    if ((a->flags & RF_NP_F_COVER) && memcmp(a->cover_bytes, b->cover_bytes, 8) != 0) return 0;
    (void)include_vol;
    return 1;
}

uint8_t rf_np_map_http_ack(int http_status) {
    if (http_status == 200) return RF_MC_ACK_OK;
    if (http_status == 400 || http_status == 404 || http_status == 409) return RF_MC_ACK_UNSUPPORTED;
    return RF_MC_ACK_UNAVAILABLE;
}

int rf_np_watch_step(rf_np_watch_slot_t *ws, uint64_t now_ms, int is_sync_req, int eligible) {
    if (!ws) return 0;
    if (!eligible) {
        ws->watching = 0;
        ws->first_ms = 0;
        ws->last_ms = 0;
        return 0;
    }
    if (is_sync_req) {
        if (ws->last_ms > 0 && now_ms >= ws->last_ms && now_ms - ws->last_ms <= 2000ULL) {
            ws->watching = 1;
        } else if (!ws->watching) {
            ws->first_ms = now_ms;
        }
        ws->last_ms = now_ms;
    } else if (ws->watching && ws->last_ms > 0 && now_ms > ws->last_ms && now_ms - ws->last_ms > 3000ULL) {
        ws->watching = 0;
        ws->first_ms = 0;
    }
    return ws->watching;
}

int rf_np_dedupe_begin(rf_np_dedupe_t *d, uint8_t counter, uint8_t *out_status) {
    if (!d || counter == 0) return -1;
    if (d->version_reset_hint && counter == 1) {
        d->version_reset_hint = 0;
        d->valid = 0;
    }
    if (d->valid && d->last_counter == counter) {
        if (d->pending) return 2; /* still checking: suppress duplicate ACK until done */
        if (out_status) *out_status = d->last_status;
        return 1; /* repeat: ACK with saved status, do not execute again */
    }
    d->pending = 1;
    d->last_counter = counter;
    d->valid = 1;
    return 0;
}

void rf_np_dedupe_finish(rf_np_dedupe_t *d, uint8_t counter, uint8_t status) {
    if (!d || d->last_counter != counter) return;
    d->last_status = status;
    d->pending = 0;
    d->valid = 1;
}

void rf_np_dedupe_on_version_report(rf_np_dedupe_t *d) {
    if (!d) return;
    d->version_reset_hint = 1;
}

/* Advances the cover stream window ONLY when the remote reports strictly more contiguous chunks
 * (contig > base && contig <= tot_chunks). Keeps base and counts a retry when contig == base or
 * when the ACK timed out. Returns 1 on progress, 0 on retry, -1 when retry limit (3) is hit. */
int rf_np_cover_advance(uint16_t base, uint16_t tot_chunks, int ack_ok, uint16_t contig,
                        uint16_t *out_base, int *retries) {
    if (out_base) *out_base = base;
    if (ack_ok && contig > base && contig <= tot_chunks) {
        if (out_base) *out_base = contig;
        if (retries) *retries = 0;
        return 1;
    }
    if (retries && ++(*retries) >= 3) return -1;
    return 0;
}

void rf_np_cover_retry_reset(rf_np_cover_retry_t *r) {
    if (!r) return;
    memset(r, 0, sizeof(*r));
}

int rf_np_cover_should_try(const rf_np_cover_retry_t *r, const char *hash, uint64_t now_ms) {
    if (!r || !hash || !hash[0]) return 0;
    if (strcmp(r->fail_hex, hash) != 0) return 1;
    if (r->gave_up) return 0;
    return now_ms >= r->next_retry_ms;
}

void rf_np_cover_note_result(rf_np_cover_retry_t *r, const char *hash, int ok, uint64_t now_ms) {
    if (!r) return;
    if (ok || !hash || !hash[0]) {
        memset(r, 0, sizeof(*r));
        return;
    }
    if (strcmp(r->fail_hex, hash) != 0) {
        snprintf(r->fail_hex, sizeof(r->fail_hex), "%s", hash);
        r->fail_count = 1;
        r->gave_up = 0;
    } else {
        r->fail_count++;
    }
    if (r->fail_count >= 3) {
        r->gave_up = 1;
        r->next_retry_ms = 0;
    } else {
        uint64_t backoff = (r->fail_count == 1) ? 5000ULL : 15000ULL;
        r->next_retry_ms = now_ms + backoff;
    }
}

static void emit_text_parts(const char *text, uint8_t p0, uint8_t p1, uint8_t gen,
                            uint8_t out_payloads[6][25], int *n) {
    if (!text || !text[0]) return;
    size_t len = strlen(text);
    size_t c0 = rf_np_utf8_cut(text, RF_NP_TEXT_PART);
    if (c0 > 0 && *n < 6) {
        uint8_t *p = out_payloads[(*n)++];
        memset(p, 0, 25);
        p[0] = p0;
        p[1] = gen;
        p[2] = (uint8_t)c0;
        memcpy(&p[3], text, c0);
    }
    if (c0 < len && p1 != 0xFF && *n < 6) {
        size_t c1 = rf_np_utf8_cut(text + c0, RF_NP_TEXT_PART);
        if (c1 > 0) {
            uint8_t *p = out_payloads[(*n)++];
            memset(p, 0, 25);
            p[0] = p1;
            p[1] = gen;
            p[2] = (uint8_t)c1;
            memcpy(&p[3], text + c0, c1);
        }
    }
}

int rf_np_build_payloads(const rf_np_state_t *st, uint8_t gen, uint64_t now_ms,
                         int include_volume, int force_clear, int time_only,
                         uint8_t out_payloads[6][25]) {
    if (!out_payloads) return 0;
    if (force_clear || !st || !st->has_session) {
        uint8_t *p = out_payloads[0];
        memset(p, 0, 25);
        p[0] = RF_NP_PART_META;
        p[1] = gen;
        p[2] = RF_NP_STOPPED;
        return 1;
    }

    uint8_t flags = st->flags;
    if (!include_volume) flags = (uint8_t)(flags & ~(RF_NP_F_VOLUME | RF_NP_F_MUTED));
    uint32_t el = rf_np_extrapolate(st, now_ms);

    if (time_only) {
        uint8_t *p = out_payloads[0];
        memset(p, 0, 25);
        p[0] = RF_NP_PART_TIME;
        p[1] = gen;
        p[2] = (uint8_t)((st->state & 0x0Fu) | ((st->repeat & 0x0Fu) << 4));
        p[3] = (uint8_t)(flags & ~RF_NP_F_COVER);
        p[4] = (flags & RF_NP_F_VOLUME) ? st->volume : 0;
        if (flags & RF_NP_F_ELAPSED) put_u24_le(&p[5], el);
        if (flags & RF_NP_F_DURATION) put_u24_le(&p[8], st->duration);
        return 1;
    }

    int n = 0;
    emit_text_parts(st->title, RF_NP_PART_TITLE, RF_NP_PART_TITLE2, gen, out_payloads, &n);
    emit_text_parts(st->artist, RF_NP_PART_ARTIST, RF_NP_PART_ARTIST2, gen, out_payloads, &n);
    emit_text_parts(st->app, RF_NP_PART_APP, 0xFF, gen, out_payloads, &n);

    uint8_t *m = out_payloads[n++];
    memset(m, 0, 25);
    m[0] = RF_NP_PART_META;
    m[1] = gen;
    m[2] = (uint8_t)((st->state & 0x0Fu) | ((st->repeat & 0x0Fu) << 4));
    memcpy(&m[3], st->dev_short, RF_NP_ID_LEN);
    m[7] = flags;
    m[8] = (flags & RF_NP_F_VOLUME) ? st->volume : 0;
    m[9] = (uint8_t)(st->controls & 0xFFu);
    m[10] = (uint8_t)((st->controls >> 8) & 0xFFu);
    if (flags & RF_NP_F_ELAPSED) put_u24_le(&m[11], el);
    if (flags & RF_NP_F_DURATION) put_u24_le(&m[14], st->duration);
    if (flags & RF_NP_F_COVER) memcpy(&m[17], st->cover_bytes, 8);
    return n;
}

/* ---- hub_rf runtime ---- */

typedef struct {
    int cleared_once;             /* first 0x3F after hub_rf start is META state 0 */
    int known;                    /* last sent matches what slot ACKed */
    int has_sent;
    int inflight;
    int silent;
    int need_version_resend;
    uint8_t gen;
    uint8_t last_started_gen;
    int has_started_text;
    rf_np_state_t started_st;
    rf_np_state_t sent;
    int sent_vol_included;
    char last_meta_device[64];    /* full id of last META sent to slot */
    char last_cover_hex[17];      /* cover already delivered for this slot */
    rf_np_cover_retry_t cover_retry;
    uint64_t last_send_ms;
    uint64_t last_time_sync_ms;
    unsigned reports;
    unsigned heard;
    rf_np_watch_slot_t watch;
    rf_np_dedupe_t dedupe;
    uint64_t cover_hold_until_ms; /* yield after key frame */
} rf_np_slot_t;

static pthread_mutex_t s_np_lock = PTHREAD_MUTEX_INITIALIZER;
static int s_have_state;
static rf_np_state_t s_cur;
static rf_np_slot_t s_slots[MAX_PAIRED_REMOTES + 1];
static char s_last_act[32] = "-1";
static uint64_t s_last_fetch_ms;
static uint64_t s_last_watch_post_ms;
static int s_watch_dirty = 1;
static char s_last_watch_body[128];
static volatile int s_cover_inflight;
static volatile int s_cover_abort;
static char s_cover_inflight_hash[17];
static pthread_cond_t s_cover_done_cond = PTHREAD_COND_INITIALIZER;
static volatile int s_daemon_fetch_inflight;

static pthread_mutex_t s_cack_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_cack_cond = PTHREAD_COND_INITIALIZER;
static uint8_t s_cack_slot;
static uint16_t s_cack_contig;
static unsigned s_cack_gen;

void rf_now_playing_note_stream_ack(uint8_t slot, const uint8_t *payload) {
    if (!rf_ack_is_stream_only(payload)) return;
    uint16_t contig = (uint16_t)((uint16_t)payload[2] | ((uint16_t)payload[3] << 8));
    pthread_mutex_lock(&s_cack_lock);
    if (s_cover_inflight && slot == s_cack_slot) {
        s_cack_contig = contig;
        s_cack_gen++;
        pthread_cond_signal(&s_cack_cond);
    }
    pthread_mutex_unlock(&s_cack_lock);
}

static int wait_cover_stream_ack(unsigned prev_gen, int timeout_ms, uint16_t *out_contig) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += timeout_ms / 1000;
    ts.tv_nsec += (long)(timeout_ms % 1000) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_sec++;
        ts.tv_nsec -= 1000000000L;
    }
    int ok = 0;
    pthread_mutex_lock(&s_cack_lock);
    while (s_cack_gen == prev_gen && !s_cover_abort && g_running) {
        if (pthread_cond_timedwait(&s_cack_cond, &s_cack_lock, &ts) == ETIMEDOUT) break;
    }
    if (s_cack_gen != prev_gen) {
        if (out_contig) *out_contig = s_cack_contig;
        ok = 1;
    }
    pthread_mutex_unlock(&s_cack_lock);
    return ok;
}

void rf_now_playing_reset_for_tests(void) {
    pthread_mutex_lock(&s_np_lock);
    s_have_state = 0;
    memset(&s_cur, 0, sizeof(s_cur));
    memset(s_slots, 0, sizeof(s_slots));
    snprintf(s_last_act, sizeof(s_last_act), "-1");
    s_last_fetch_ms = 0;
    s_last_watch_post_ms = 0;
    s_watch_dirty = 1;
    s_last_watch_body[0] = '\0';
    s_cover_inflight = 0;
    s_cover_abort = 0;
    s_cover_inflight_hash[0] = '\0';
    s_daemon_fetch_inflight = 0;
    pthread_mutex_unlock(&s_np_lock);
}

void rf_now_playing_abort_cover_wait(int timeout_ms) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    if (timeout_ms < 0) timeout_ms = 0;
    ts.tv_sec += timeout_ms / 1000;
    ts.tv_nsec += (long)(timeout_ms % 1000) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_sec++;
        ts.tv_nsec -= 1000000000L;
    }
    pthread_mutex_lock(&s_np_lock);
    if (s_cover_inflight) {
        s_cover_abort = 1;
        pthread_mutex_lock(&s_cack_lock);
        pthread_cond_broadcast(&s_cack_cond);
        pthread_mutex_unlock(&s_cack_lock);
        while (s_cover_inflight) {
            if (pthread_cond_timedwait(&s_cover_done_cond, &s_np_lock, &ts) == ETIMEDOUT) break;
        }
    }
    pthread_mutex_unlock(&s_np_lock);
}

static bool radio_taken_non_icon(void) {
    return is_ota_busy() || g_rf_ota.status_code == 3 || rf_plugin_busy() || rf_blob_busy() ||
           rf_config_push_active();
}

static bool radio_taken(void) {
    return radio_taken_non_icon() || rf_icon_push_active();
}

static bool slot_has_np(int slot) {
    return slot >= 1 && slot <= MAX_PAIRED_REMOTES &&
           g_paired_remotes[slot - 1].active &&
           (g_remote_versions[slot - 1].caps & RF_CAP_NOW_PLAYING);
}

static int slot_includes_volume(int slot, const rf_np_state_t *st) {
    if (!st || !st->has_session || !st->activity[0]) return 0;
    char vol_dev[64] = {0};
    if (!rf_keymap_volume_device((uint8_t)slot, st->activity, vol_dev, sizeof(vol_dev))) return 0;
    return strcmp(vol_dev, st->device) == 0;
}

static int local_http_get_json(int port, const char *path, cJSON **out) {
    if (out) *out = NULL;
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return -1;
    struct timeval tv = { .tv_sec = 0, .tv_usec = 800000 };
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    struct sockaddr_in sin;
    memset(&sin, 0, sizeof(sin));
    sin.sin_family = AF_INET;
    sin.sin_port = htons((uint16_t)port);
    sin.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(s, (struct sockaddr *)&sin, sizeof(sin)) != 0) {
        close(s);
        return -1;
    }
    char req[256];
    int rl = snprintf(req, sizeof(req),
                      "GET %s HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nConnection: close\r\n\r\n",
                      path, port);
    if (rl <= 0 || send(s, req, (size_t)rl, MSG_NOSIGNAL) <= 0) {
        close(s);
        return -1;
    }
    char buf[8192];
    size_t got = 0;
    while (got + 1 < sizeof(buf)) {
        ssize_t n = recv(s, buf + got, sizeof(buf) - 1 - got, 0);
        if (n <= 0) break;
        got += (size_t)n;
    }
    close(s);
    buf[got] = '\0';
    int status = -1;
    if (strncmp(buf, "HTTP/1.", 7) == 0) status = atoi(buf + 9);
    char *body = strstr(buf, "\r\n\r\n");
    if (out && body && body[4]) *out = cJSON_Parse(body + 4);
    return status;
}

int rf_now_playing_set_json(const cJSON *root) {
    rf_np_state_t next;
    uint64_t now = get_monotonic_ms();
    if (!rf_np_parse_snapshot(root, now, &next)) return -1;

    pthread_mutex_lock(&s_np_lock);
    s_have_state = 1;
    s_cur = next;
    /* Section 6: abort an in-flight cover only when the session ends or the cover hash changes;
     * volume/pause/seek updates for the same cover let the transfer keep running. */
    if (s_cover_inflight &&
        (!next.has_session || !(next.flags & RF_NP_F_COVER) || !next.cover_hex[0] ||
         strcmp(s_cover_inflight_hash, next.cover_hex) != 0)) {
        s_cover_abort = 1;
        pthread_mutex_lock(&s_cack_lock);
        pthread_cond_broadcast(&s_cack_cond);
        pthread_mutex_unlock(&s_cack_lock);
    }
    pthread_mutex_unlock(&s_np_lock);
    return 0;
}

static void build_watch_body_locked(char *out, size_t out_sz) {
    int off = snprintf(out, out_sz, "{\"slots\":[");
    int first = 1;
    for (int slot = 1; slot <= MAX_PAIRED_REMOTES; slot++) {
        if (s_slots[slot].watch.watching && slot_has_np(slot)) {
            off += snprintf(out + off, out_sz - (size_t)off, "%s%d", first ? "" : ",", slot);
            first = 0;
        }
    }
    snprintf(out + off, out_sz - (size_t)off, "]}");
}

cJSON *rf_now_playing_media_watch_json(void) {
    cJSON *o = cJSON_CreateObject();
    if (!o) return NULL;
    cJSON_AddBoolToObject(o, "ok", 1);
    cJSON *arr = cJSON_AddArrayToObject(o, "slots");
    pthread_mutex_lock(&s_np_lock);
    for (int slot = 1; slot <= MAX_PAIRED_REMOTES; slot++) {
        if (arr && s_slots[slot].watch.watching && slot_has_np(slot)) {
            cJSON_AddItemToArray(arr, cJSON_CreateNumber(slot));
        }
    }
    pthread_mutex_unlock(&s_np_lock);
    return o;
}

void rf_now_playing_on_sync_request(uint8_t slot) {
    if (slot < 1 || slot > MAX_PAIRED_REMOTES) return;
    uint64_t now = get_monotonic_ms();
    char act[32] = "-1";
    get_current_activity(act, sizeof(act));
    int eligible = (act[0] && strcmp(act, "-1") != 0 && slot_has_np(slot));

    pthread_mutex_lock(&s_np_lock);
    rf_np_slot_t *sl = &s_slots[slot];
    int prev = sl->watch.watching;
    int cur = rf_np_watch_step(&sl->watch, now, 1, eligible);
    if (cur != prev) s_watch_dirty = 1;
    sl->heard++;
    sl->silent = 0;
    pthread_mutex_unlock(&s_np_lock);
}

void rf_now_playing_on_version_report(uint8_t slot) {
    if (slot < 1 || slot > MAX_PAIRED_REMOTES) return;
    pthread_mutex_lock(&s_np_lock);
    rf_np_slot_t *sl = &s_slots[slot];
    sl->known = 0;
    sl->need_version_resend = 1;
    sl->reports++;
    sl->heard++;
    sl->silent = 0;
    sl->last_cover_hex[0] = '\0';
    rf_np_cover_retry_reset(&sl->cover_retry);
    rf_np_dedupe_on_version_report(&sl->dedupe);
    pthread_mutex_unlock(&s_np_lock);
}

void rf_now_playing_on_key(uint8_t slot) {
    if (slot < 1 || slot > MAX_PAIRED_REMOTES) return;
    uint64_t now = get_monotonic_ms();
    pthread_mutex_lock(&s_np_lock);
    s_slots[slot].cover_hold_until_ms = now + 2000ULL;
    if (s_cover_inflight) {
        s_cover_abort = 1;
        pthread_mutex_lock(&s_cack_lock);
        pthread_cond_broadcast(&s_cack_cond);
        pthread_mutex_unlock(&s_cack_lock);
    }
    pthread_mutex_unlock(&s_np_lock);
}

void rf_now_playing_on_activity_change(const char *act_id) {
    const char *a = (act_id && act_id[0]) ? act_id : "-1";
    pthread_mutex_lock(&s_np_lock);
    if (strcmp(s_last_act, "-1") != 0 && strcmp(a, "-1") == 0) {
        /* Forget what slots ACKed once when the activity ends (Section 7). */
        for (int slot = 1; slot <= MAX_PAIRED_REMOTES; slot++) {
            s_slots[slot].known = 0;
            s_slots[slot].has_sent = 0;
            s_slots[slot].has_started_text = 0;
            s_slots[slot].last_cover_hex[0] = '\0';
            rf_np_cover_retry_reset(&s_slots[slot].cover_retry);
            s_slots[slot].watch.watching = 0;
            s_slots[slot].watch.first_ms = 0;
            s_slots[slot].watch.last_ms = 0;
        }
        s_watch_dirty = 1;
    }
    snprintf(s_last_act, sizeof(s_last_act), "%s", a);
    pthread_mutex_unlock(&s_np_lock);
}

/* ---- RF_MSG_MEDIA_CONTROL (0x48) worker ---- */

typedef struct {
    uint8_t slot;
    uint8_t seq;
    uint8_t counter;
    uint8_t dev_short[RF_NP_ID_LEN];
    uint8_t control;
    uint8_t act_flags;
    int32_t value;
} mc_job_t;

static void *mc_worker(void *arg) {
    mc_job_t job = *(mc_job_t *)arg;
    free(arg);

    uint8_t ack_status = RF_MC_ACK_UNAVAILABLE;
    char full_dev[64] = {0};

    if (job.control >= MC_COUNT) {
        ack_status = RF_MC_ACK_UNSUPPORTED;
        goto finish;
    }

    pthread_mutex_lock(&s_np_lock);
    snprintf(full_dev, sizeof(full_dev), "%s", s_slots[job.slot].last_meta_device);
    pthread_mutex_unlock(&s_np_lock);

    char expected[RF_NP_ID_LEN + 1] = {0};
    snprintf(expected, sizeof(expected), "%.*s", RF_NP_ID_LEN, full_dev);
    if (!full_dev[0] || memcmp(job.dev_short, expected, RF_NP_ID_LEN) != 0) {
        ack_status = RF_MC_ACK_NO_DEVICE;
        goto finish;
    }

    const char *ctl_name = media_control_name((int)job.control);
    const char *action = "tap";
    if (job.act_flags & RF_CMD_FLAG_PRESS) action = "press";
    else if (job.act_flags & RF_CMD_FLAG_HOLD) action = "hold";
    else if (job.act_flags & RF_CMD_FLAG_RELEASE) action = "release";

    cJSON *req = cJSON_CreateObject();
    if (!req) goto finish;
    cJSON_AddStringToObject(req, "device", full_dev);
    cJSON_AddStringToObject(req, "control", ctl_name);
    if (media_control_allows_value((int)job.control)) {
        cJSON_AddNumberToObject(req, "value", (double)job.value);
    }
    cJSON_AddStringToObject(req, "action", action);
    cJSON_AddBoolToObject(req, "live", 1);
    cJSON_AddStringToObject(req, "origin", "remote");
    cJSON_AddNumberToObject(req, "slot", job.slot);
    char *body = cJSON_PrintUnformatted(req);
    cJSON_Delete(req);
    if (!body) goto finish;

    char resp[512];
    int st = http_request_local(DAEMON_PORT, "POST", "/api/media/control", body, resp, sizeof(resp), 1500);
    free(body);
    ack_status = (st < 0) ? RF_MC_ACK_UNAVAILABLE : rf_np_map_http_ack(st);

finish:
    pthread_mutex_lock(&s_np_lock);
    rf_np_dedupe_finish(&s_slots[job.slot].dedupe, job.counter, ack_status);
    pthread_mutex_unlock(&s_np_lock);

    rf_frame_t ack;
    rf_build_ack(&ack, job.slot, job.seq, ack_status);
    rf_send_frame(&ack);
    return NULL;
}

void rf_now_playing_handle_control(const rf_frame_t *f) {
    if (!f) return;
    uint8_t slot = (uint8_t)(f->dev_slot & 0x0Fu);
    if (slot < 1 || slot > MAX_PAIRED_REMOTES) return;
    uint8_t counter = f->payload[10];
    if (counter == 0) {
        rf_frame_t ack;
        rf_build_ack(&ack, slot, f->seq, RF_MC_ACK_UNSUPPORTED);
        rf_send_frame(&ack);
        return;
    }

    uint8_t saved_status = 0;
    pthread_mutex_lock(&s_np_lock);
    int dup = rf_np_dedupe_begin(&s_slots[slot].dedupe, counter, &saved_status);
    pthread_mutex_unlock(&s_np_lock);

    if (dup == 1) {
        rf_frame_t ack;
        rf_build_ack(&ack, slot, f->seq, saved_status);
        rf_send_frame(&ack);
        return;
    }
    if (dup != 0) return;

    mc_job_t *job = (mc_job_t *)calloc(1, sizeof(*job));
    if (!job) {
        pthread_mutex_lock(&s_np_lock);
        rf_np_dedupe_finish(&s_slots[slot].dedupe, counter, RF_MC_ACK_UNAVAILABLE);
        pthread_mutex_unlock(&s_np_lock);
        rf_frame_t ack;
        rf_build_ack(&ack, slot, f->seq, RF_MC_ACK_UNAVAILABLE);
        rf_send_frame(&ack);
        return;
    }
    job->slot = slot;
    job->seq = f->seq;
    job->counter = counter;
    memcpy(job->dev_short, f->payload, RF_NP_ID_LEN);
    job->control = f->payload[4];
    job->act_flags = f->payload[5];
    uint32_t uval = (uint32_t)f->payload[6] | ((uint32_t)f->payload[7] << 8) |
                    ((uint32_t)f->payload[8] << 16) | ((uint32_t)f->payload[9] << 24);
    job->value = (int32_t)uval;

    pthread_t th;
    if (rf_create_thread(&th, 64 * 1024, mc_worker, job) == 0) {
        pthread_detach(th);
    } else {
        free(job);
        pthread_mutex_lock(&s_np_lock);
        rf_np_dedupe_finish(&s_slots[slot].dedupe, counter, RF_MC_ACK_UNAVAILABLE);
        pthread_mutex_unlock(&s_np_lock);
        rf_frame_t ack;
        rf_build_ack(&ack, slot, f->seq, RF_MC_ACK_UNAVAILABLE);
        rf_send_frame(&ack);
    }
}

/* ---- 0x3F sender worker ---- */

typedef struct {
    uint8_t slot;
    uint8_t gen;
    int force_clear;
    int time_only;
    int include_vol;
    unsigned reports;
    unsigned heard;
    uint64_t now_ms;
    rf_np_state_t st;
} np_send_job_t;

static int send_np_payload(uint8_t slot, const uint8_t payload[25]) {
    rf_frame_t f;
    rf_build_frame(&f, slot, RF_MSG_NOW_PLAYING, ++g_tx_seq, RF_FLAG_ACK_REQ, payload, 25);
    for (int attempt = 0; attempt < 3 && g_running; attempt++) {
        if (radio_taken()) return -2;
        if (rf_send_frame_acked(&f, 300) == 0) return 0;
    }
    return -1;
}

static void *np_send_worker(void *arg) {
    np_send_job_t job = *(np_send_job_t *)arg;
    free(arg);

    uint8_t payloads[6][25];
    int n = rf_np_build_payloads(&job.st, job.gen, job.now_ms, job.include_vol,
                                 job.force_clear, job.time_only, payloads);
    int rc = 0;
    for (int i = 0; i < n; i++) {
        rc = send_np_payload(job.slot, payloads[i]);
        if (rc != 0) break;
    }

    pthread_mutex_lock(&s_np_lock);
    rf_np_slot_t *sl = &s_slots[job.slot];
    if (rc == 0) {
        uint64_t sent_ms = get_monotonic_ms();
        if (job.force_clear) {
            sl->cleared_once = 1;
            sl->last_meta_device[0] = '\0';
            sl->last_cover_hex[0] = '\0';
            rf_np_cover_retry_reset(&sl->cover_retry);
            sl->has_sent = 0;
            sl->last_send_ms = sent_ms;
            if (!s_cur.has_session) {
                /* Already cleared and nothing is playing: stay quiet instead of sending META 0 every second. */
                sl->known = (job.reports == sl->reports);
                sl->has_started_text = 0;
                memset(&sl->sent, 0, sizeof(sl->sent));
                if (job.reports == sl->reports) sl->need_version_resend = 0;
            } else {
                sl->known = 0;
            }
        } else {
            sl->cleared_once = 1;
            sl->known = (job.reports == sl->reports);
            sl->has_sent = job.st.has_session ? 1 : 0;
            sl->gen = job.gen;
            sl->sent = job.st;
            sl->sent_vol_included = job.include_vol;
            sl->last_send_ms = sent_ms;
            if (job.time_only || job.st.has_session) sl->last_time_sync_ms = sent_ms;
            if (job.st.has_session) {
                snprintf(sl->last_meta_device, sizeof(sl->last_meta_device), "%s", job.st.device);
            } else {
                sl->has_started_text = 0;
                sl->last_meta_device[0] = '\0';
                sl->last_cover_hex[0] = '\0';
                rf_np_cover_retry_reset(&sl->cover_retry);
            }
            if (job.reports == sl->reports) sl->need_version_resend = 0;
        }
    } else if (rc == -2) {
        /* preempted by radio_taken(); poll retries next tick */
    } else if (job.heard == sl->heard) {
        sl->silent = 1;
    }
    sl->inflight = 0;
    pthread_mutex_unlock(&s_np_lock);
    return NULL;
}

/* ---- Streamed cover push (icon type 3, RF_PM_TRANSFER + RF_FLAG_STREAM) ---- */

typedef struct {
    uint8_t slot;
    char hash[17];
} cover_job_t;

static void cover_note_slot_result(uint8_t slot, const char *hash, int ok, int count_failure) {
    uint64_t now = get_monotonic_ms();
    pthread_mutex_lock(&s_np_lock);
    rf_np_slot_t *sl = &s_slots[slot];
    if (ok) {
        snprintf(sl->last_cover_hex, sizeof(sl->last_cover_hex), "%s", hash);
        rf_np_cover_note_result(&sl->cover_retry, hash, 1, now);
    } else if (count_failure) {
        rf_np_cover_note_result(&sl->cover_retry, hash, 0, now);
    }
    pthread_mutex_unlock(&s_np_lock);
}

static void cover_worker_finish(void) {
    pthread_mutex_lock(&s_np_lock);
    s_cover_inflight = 0;
    s_cover_inflight_hash[0] = '\0';
    pthread_cond_broadcast(&s_cover_done_cond);
    pthread_mutex_unlock(&s_np_lock);
}

static void *cover_stream_worker(void *arg) {
    cover_job_t job = *(cover_job_t *)arg;
    free(arg);

    char path[128];
    snprintf(path, sizeof(path), "%s/%s.png", RF_MEDIA_COVER_CACHE_DIR, job.hash);
    struct stat st;
    if (stat(path, &st) != 0 || st.st_size <= 0 || st.st_size > RF_MEDIA_COVER_MAX_BYTES) {
        cover_note_slot_result(job.slot, job.hash, 0, 1);
        cover_worker_finish();
        return NULL;
    }
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        cover_note_slot_result(job.slot, job.hash, 0, 1);
        cover_worker_finish();
        return NULL;
    }
    uint32_t tot_bytes = (uint32_t)st.st_size;
    uint8_t *buf = (uint8_t *)malloc(tot_bytes);
    if (!buf || fread(buf, 1, tot_bytes, fp) != tot_bytes) {
        fclose(fp);
        free(buf);
        cover_note_slot_result(job.slot, job.hash, 0, 1);
        cover_worker_finish();
        return NULL;
    }
    fclose(fp);

    uint16_t tot_chunks = (uint16_t)((tot_bytes + 21) / 22);
    uint16_t crc = rf_crc16(buf, tot_bytes);

    rf_frame_t frame;
    uint8_t sp[25] = {0};
    sp[0] = RF_ICON_TYPE_MEDIA_COVER;
    sp[1] = (uint8_t)(tot_bytes & 0xFFu);
    sp[2] = (uint8_t)((tot_bytes >> 8) & 0xFFu);
    sp[3] = (uint8_t)(tot_chunks & 0xFFu);
    sp[4] = (uint8_t)((tot_chunks >> 8) & 0xFFu);
    memcpy(&sp[5], job.hash, 16);

    int started = 0;
    for (int attempt = 0; attempt < 3 && g_running && !s_cover_abort && !radio_taken(); attempt++) {
        rf_build_frame(&frame, job.slot, RF_MSG_ICON_START, ++g_tx_seq, RF_FLAG_ACK_REQ, sp, 25);
        if (rf_send_frame_acked(&frame, 500) == 0) { started = 1; break; }
    }
    if (!started) {
        cover_note_slot_result(job.slot, job.hash, 0, !s_cover_abort && !radio_taken());
        free(buf);
        cover_worker_finish();
        return NULL;
    }
    if (g_ack_status == RF_ICON_STATUS_ALREADY_EXISTS) {
        cover_note_slot_result(job.slot, job.hash, 1, 0);
        free(buf);
        cover_worker_finish();
        return NULL;
    }
    if (g_ack_status != RF_ICON_STATUS_OK || g_ack_payload[4] != RF_PUSH_STREAMED) {
        cover_note_slot_result(job.slot, job.hash, 0, 1);
        free(buf);
        cover_worker_finish();
        return NULL;
    }

    pthread_mutex_lock(&s_cack_lock);
    s_cack_slot = job.slot;
    s_cack_contig = 0;
    unsigned ack_gen = s_cack_gen;
    pthread_mutex_unlock(&s_cack_lock);

    rf_set_power_mode(RF_PM_TRANSFER);
    uint16_t base = 0;
    int retries = 0;
    int ok = 1;
    while (base < tot_chunks && g_running && !s_cover_abort && !radio_taken()) {
        uint16_t win = (uint16_t)(tot_chunks - base);
        if (win > 15) win = 15;

        pthread_mutex_lock(&s_cack_lock);
        ack_gen = s_cack_gen;
        pthread_mutex_unlock(&s_cack_lock);

        for (uint16_t i = 0; i < win && g_running && !s_cover_abort && !radio_taken(); i++) {
            uint16_t idx = (uint16_t)(base + i);
            uint32_t off = (uint32_t)idx * 22u;
            uint8_t clen = (uint8_t)((tot_bytes - off > 22u) ? 22u : (tot_bytes - off));
            uint8_t cp[25] = {0};
            cp[0] = (uint8_t)(idx & 0xFFu);
            cp[1] = (uint8_t)((idx >> 8) & 0xFFu);
            cp[2] = clen;
            memcpy(&cp[3], buf + off, clen);
            uint8_t flags = RF_FLAG_STREAM | ((i + 1 == win) ? RF_FLAG_ACK_REQ : 0);
            rf_build_frame(&frame, job.slot, RF_MSG_ICON_CHUNK, (uint8_t)(idx & 0xFFu), flags, cp, (size_t)(3 + clen));
            frame.hdr_flag = (uint8_t)(0x50 | (idx & 0x0Fu));
            rf_send_frame(&frame);
            if (i + 1 < win) {
                usleep(2000); /* 2 ms spacing in RF_PM_TRANSFER (Section 6) */
            } else {
                uint16_t contig = 0;
                int ack_ok = wait_cover_stream_ack(ack_gen, 400, &contig);
                int adv = rf_np_cover_advance(base, tot_chunks, ack_ok, contig, &base, &retries);
                if (adv < 0) {
                    ok = 0;
                } else if (adv == 0) {
                    usleep(20000);
                }
            }
        }
        if (!ok) break;
    }

    int stored = 0;
    if (ok && base >= tot_chunks && g_running && !s_cover_abort && !radio_taken()) {
        uint8_t ep[25] = {0};
        ep[0] = (uint8_t)(crc & 0xFFu);
        ep[1] = (uint8_t)((crc >> 8) & 0xFFu);
        rf_build_frame(&frame, job.slot, RF_MSG_ICON_END, ++g_tx_seq, RF_FLAG_ACK_REQ, ep, 2);
        if (rf_send_frame_acked(&frame, 1000) == 0 && g_ack_status == 0x00) {
            stored = 1;
        }
    }
    cover_note_slot_result(job.slot, job.hash, stored, !stored && !s_cover_abort && !radio_taken());

    /* Do not drop RF_PM_TRANSFER out from under an OTA, plugin, blob, or config push.
     * When only a custom icon push is waiting, restore RF_PM_ACTIVE: it has not sent
     * ICON_START yet and enters RF_PM_TRANSFER itself if it sends a blob. */
    if (!radio_taken_non_icon()) rf_set_power_mode(RF_PM_ACTIVE);
    free(buf);
    cover_worker_finish();
    return NULL;
}

static void *daemon_fetch_worker(void *arg) {
    (void)arg;
    cJSON *root = NULL;
    int st = local_http_get_json(DAEMON_PORT, "/api/media/now-playing", &root);
    if (st == 200 && root) {
        (void)rf_now_playing_set_json(root);
    }
    cJSON_Delete(root);
    s_daemon_fetch_inflight = 0;
    return NULL;
}

void rf_now_playing_poll(void) {
    uint64_t now = get_monotonic_ms();
    char act[32] = "-1";
    get_current_activity(act, sizeof(act));
    rf_now_playing_on_activity_change(act);

    /* Watch expiry + POST /api/rf/media-watch to hub_daemon (retry every 1 s). */
    char watch_body[128] = {0};
    int post_watch = 0;
    pthread_mutex_lock(&s_np_lock);
    for (int slot = 1; slot <= MAX_PAIRED_REMOTES; slot++) {
        int elig = (act[0] && strcmp(act, "-1") != 0 && slot_has_np(slot));
        int prev = s_slots[slot].watch.watching;
        int cur = rf_np_watch_step(&s_slots[slot].watch, now, 0, elig);
        if (cur != prev) s_watch_dirty = 1;
    }
    build_watch_body_locked(watch_body, sizeof(watch_body));
    if (s_watch_dirty || strcmp(watch_body, s_last_watch_body) != 0) {
        if (s_last_watch_post_ms == 0 || now - s_last_watch_post_ms >= 1000ULL) {
            post_watch = 1;
            s_last_watch_post_ms = now;
        }
    }
    pthread_mutex_unlock(&s_np_lock);

    if (post_watch) {
        char resp[128];
        if (http_request_local(DAEMON_PORT, "POST", "/api/rf/media-watch", watch_body, resp, sizeof(resp), 400) == 200) {
            pthread_mutex_lock(&s_np_lock);
            snprintf(s_last_watch_body, sizeof(s_last_watch_body), "%s", watch_body);
            s_watch_dirty = 0;
            pthread_mutex_unlock(&s_np_lock);
        }
    }

    /* Fetch initial snapshot from hub_daemon every 5 s until received. */
    int need_fetch = 0;
    pthread_mutex_lock(&s_np_lock);
    if (!s_have_state && !s_daemon_fetch_inflight &&
        (s_last_fetch_ms == 0 || now - s_last_fetch_ms >= 5000ULL)) {
        need_fetch = 1;
        s_last_fetch_ms = now;
        s_daemon_fetch_inflight = 1;
    }
    pthread_mutex_unlock(&s_np_lock);
    if (need_fetch) {
        pthread_t th;
        if (rf_create_thread(&th, 64 * 1024, daemon_fetch_worker, NULL) == 0) {
            pthread_detach(th);
        } else {
            s_daemon_fetch_inflight = 0;
        }
    }

    if (radio_taken()) return;

    pthread_mutex_lock(&s_np_lock);
    if (!s_have_state) {
        pthread_mutex_unlock(&s_np_lock);
        return;
    }

    for (int slot = 1; slot <= MAX_PAIRED_REMOTES; slot++) {
        rf_np_slot_t *sl = &s_slots[slot];
        if (!slot_has_np(slot) || sl->inflight || sl->silent) continue;
        if (sl->last_send_ms > 0 && now - sl->last_send_ms < 1000ULL) continue;

        int force_clear = !sl->cleared_once;
        int inc_vol = slot_includes_volume(slot, &s_cur);
        int need_send = force_clear || !sl->known || sl->need_version_resend;
        int time_only = 0;

        if (!need_send) {
            if (sl->has_sent != s_cur.has_session) {
                need_send = 1;
            } else if (s_cur.has_session) {
                if (!rf_np_time_only_diff(&sl->sent, &s_cur, inc_vol)) {
                    need_send = 1;
                } else {
                    int diff_state = (sl->sent.state != s_cur.state) || (sl->sent.repeat != s_cur.repeat) ||
                                     (inc_vol != sl->sent_vol_included) ||
                                     ((sl->sent.flags & ~(RF_NP_F_ELAPSED | RF_NP_F_COVER)) !=
                                      (s_cur.flags & ~(RF_NP_F_ELAPSED | RF_NP_F_COVER))) ||
                                     (inc_vol && sl->sent.volume != s_cur.volume);
                    uint32_t exp_el = rf_np_extrapolate(&sl->sent, now);
                    uint32_t cur_el = rf_np_extrapolate(&s_cur, now);
                    int el_jump = (s_cur.flags & RF_NP_F_ELAPSED) &&
                                  ((cur_el > exp_el ? cur_el - exp_el : exp_el - cur_el) > 2);
                    int clock_due = (s_cur.state == RF_NP_PLAYING && (s_cur.flags & RF_NP_F_ELAPSED) &&
                                     now - sl->last_time_sync_ms >= 15000ULL);
                    if (diff_state || el_jump || clock_due) {
                        need_send = 1;
                        time_only = 1;
                    }
                }
            }
        }

        if (need_send) {
            np_send_job_t *job = (np_send_job_t *)calloc(1, sizeof(*job));
            if (!job) continue;
            job->slot = (uint8_t)slot;
            job->force_clear = force_clear;
            job->time_only = time_only;
            job->include_vol = inc_vol;
            job->reports = sl->reports;
            job->heard = sl->heard;
            job->now_ms = now;
            job->st = s_cur;
            if (!force_clear && !time_only) {
                /* Section 7: remember the last gen started and the text it stood for, so a
                 * failed META never lets the next track reuse the same gen. */
                if (!s_cur.has_session) {
                    job->gen = sl->last_started_gen;
                    sl->has_started_text = 0;
                } else if (!sl->has_started_text || !rf_np_same_track(&sl->started_st, &s_cur)) {
                    job->gen = (uint8_t)(sl->last_started_gen + 1);
                    sl->last_started_gen = job->gen;
                    sl->has_started_text = 1;
                    sl->started_st = s_cur;
                } else {
                    job->gen = sl->last_started_gen;
                }
            } else {
                job->gen = sl->gen;
            }
            sl->inflight = 1;
            pthread_t th;
            if (rf_create_thread(&th, 64 * 1024, np_send_worker, job) == 0) {
                pthread_detach(th);
            } else {
                sl->inflight = 0;
                free(job);
            }
            continue;
        }

        /* Cover streaming: only after META for same track is ACKed, while slot is watching,
         * and not during the 2 s yield after a key frame or backoff after a failed transfer. */
        if (!s_cover_inflight && !radio_taken() && sl->watch.watching && s_cur.has_session &&
            (s_cur.flags & RF_NP_F_COVER) && s_cur.cover_hex[0] &&
            strcmp(sl->last_cover_hex, s_cur.cover_hex) != 0 &&
            rf_np_cover_should_try(&sl->cover_retry, s_cur.cover_hex, now) &&
            now >= sl->cover_hold_until_ms) {
            cover_job_t *cj = (cover_job_t *)calloc(1, sizeof(*cj));
            if (cj) {
                cj->slot = (uint8_t)slot;
                snprintf(cj->hash, sizeof(cj->hash), "%s", s_cur.cover_hex);
                s_cover_abort = 0;
                snprintf(s_cover_inflight_hash, sizeof(s_cover_inflight_hash), "%s", s_cur.cover_hex);
                s_cover_inflight = 1;
                pthread_t th;
                if (rf_create_thread(&th, 64 * 1024, cover_stream_worker, cj) == 0) {
                    pthread_detach(th);
                } else {
                    s_cover_inflight = 0;
                    s_cover_inflight_hash[0] = '\0';
                    pthread_cond_broadcast(&s_cover_done_cond);
                    free(cj);
                }
            }
        }
    }
    pthread_mutex_unlock(&s_np_lock);
}
