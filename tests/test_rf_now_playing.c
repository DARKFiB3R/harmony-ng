/* Unit tests for hub_rf Now Playing helpers (docs/NOW_PLAYING_DESIGN.md sections 5-7). */
#include "../payload/source/rf_now_playing.h"
#include "../payload/source/rf_proto.h"
#include "../payload/source/media_control.h"
#include "../payload/source/rf_spi.h"
#include "../payload/source/rf_keymap.h"
#include "../payload/source/rf_config_push.h"
#include "../payload/source/rf_plugin.h"
#include "../payload/source/rf_blob.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL line %d: %s\n", __LINE__, msg); } \
} while (0)

/* Minimal stubs so rf_now_playing.c links standalone with ASan/UBSan. */
volatile bool g_running = true;
uint8_t g_tx_seq = 0;
__thread int g_ack_status = 0;
__thread uint8_t g_ack_payload[25] = {0};
paired_remote_t g_paired_remotes[MAX_PAIRED_REMOTES];
remote_version_t g_remote_versions[MAX_PAIRED_REMOTES];
rf_ota_state_t g_rf_ota;

static int g_ota_busy = 0;
bool is_ota_busy(void) { return __atomic_load_n(&g_ota_busy, __ATOMIC_ACQUIRE) != 0; }
bool rf_plugin_busy(void) { return false; }
bool rf_blob_busy(void) { return false; }
bool rf_config_push_active(void) { return false; }
static int g_icon_push_active = 0;
bool rf_icon_push_active(void) { return __atomic_load_n(&g_icon_push_active, __ATOMIC_ACQUIRE) != 0; }
bool rf_keymap_volume_device(uint8_t slot, const char *act_id, char *out, size_t sz) {
    (void)slot; (void)act_id; (void)out; (void)sz;
    return false;
}
static pthread_mutex_t g_tx_mu = PTHREAD_MUTEX_INITIALIZER;
static uint64_t g_test_now_ms = 1000;
static int g_np_frames_sent = 0;
static uint8_t g_last_np_state = 0xFF;
static int g_fail_meta_acks = 0;
static uint8_t g_np_log_part[64];
static uint8_t g_np_log_gen[64];
static int g_np_log_len = 0;
static int g_cover_start_seen = 0;
static int g_cover_end_seen = 0;
static int g_cover_chunk_seen = 0;
static int g_pm_active_calls = 0;
static int g_pm_transfer_calls = 0;
static char g_act_id[32] = "-1";

static void test_tx_reset(void) {
    pthread_mutex_lock(&g_tx_mu);
    g_np_frames_sent = 0;
    g_last_np_state = 0xFF;
    g_fail_meta_acks = 0;
    g_np_log_len = 0;
    g_cover_start_seen = 0;
    g_cover_end_seen = 0;
    g_cover_chunk_seen = 0;
    g_pm_active_calls = 0;
    g_pm_transfer_calls = 0;
    pthread_mutex_unlock(&g_tx_mu);
}

void get_current_activity(char *out, size_t sz) {
    pthread_mutex_lock(&g_tx_mu);
    snprintf(out, sz, "%s", g_act_id);
    pthread_mutex_unlock(&g_tx_mu);
}
uint64_t get_monotonic_ms(void) { return __atomic_load_n(&g_test_now_ms, __ATOMIC_ACQUIRE); }
int rf_send_frame(rf_frame_t *f) {
    if (f && f->msg_type == RF_MSG_ICON_CHUNK) {
        pthread_mutex_lock(&g_tx_mu);
        g_cover_chunk_seen++;
        pthread_mutex_unlock(&g_tx_mu);
    }
    return 0;
}
int rf_send_frame_acked(rf_frame_t *f, int timeout_ms) {
    (void)timeout_ms;
    if (!f) return -1;
    if (f->msg_type == RF_MSG_NOW_PLAYING) {
        pthread_mutex_lock(&g_tx_mu);
        g_np_frames_sent++;
        if (g_np_log_len < 64) {
            g_np_log_part[g_np_log_len] = f->payload[0];
            g_np_log_gen[g_np_log_len] = f->payload[1];
            g_np_log_len++;
        }
        if (f->payload[0] == RF_NP_PART_META) {
            if (g_fail_meta_acks > 0) {
                g_fail_meta_acks--;
                pthread_mutex_unlock(&g_tx_mu);
                return -1;
            }
            g_last_np_state = f->payload[2];
        }
        pthread_mutex_unlock(&g_tx_mu);
        return 0;
    }
    if (f->msg_type == RF_MSG_ICON_START && f->payload[0] == RF_ICON_TYPE_MEDIA_COVER) {
        pthread_mutex_lock(&g_tx_mu);
        g_cover_start_seen++;
        pthread_mutex_unlock(&g_tx_mu);
        g_ack_status = RF_ICON_STATUS_OK;
        memset(g_ack_payload, 0, sizeof(g_ack_payload));
        g_ack_payload[4] = RF_PUSH_STREAMED;
        g_ack_payload[5] = RF_ICON_TYPE_MEDIA_COVER;
        return 0;
    }
    if (f->msg_type == RF_MSG_ICON_END) {
        pthread_mutex_lock(&g_tx_mu);
        g_cover_end_seen++;
        pthread_mutex_unlock(&g_tx_mu);
        g_ack_status = 0x00;
        return 0;
    }
    return 0;
}
int rf_set_power_mode(uint8_t mode) {
    pthread_mutex_lock(&g_tx_mu);
    if (mode == RF_PM_ACTIVE) g_pm_active_calls++;
    else if (mode == RF_PM_TRANSFER) g_pm_transfer_calls++;
    pthread_mutex_unlock(&g_tx_mu);
    return 0;
}
int http_request_local(int port, const char *method, const char *path, const char *body,
                       char *resp, size_t resp_sz, int timeout_ms) {
    (void)port; (void)method; (void)path; (void)body; (void)resp; (void)resp_sz; (void)timeout_ms;
    return 200;
}

int main(void) {
    /* 1. rf_is_valid_frame accepts 0x3F and 0x48. */
    uint8_t raw[32] = {0};
    raw[0] = RF_REPORT_ID;
    raw[2] = RF_SUBID_HUB;
    raw[4] = 0x50;
    raw[5] = RF_MSG_NOW_PLAYING;
    CHECK(rf_is_valid_frame(raw, sizeof(raw)) == 1, "rf_is_valid_frame accepts 0x3F");
    raw[5] = RF_MSG_MEDIA_CONTROL;
    CHECK(rf_is_valid_frame(raw, sizeof(raw)) == 1, "rf_is_valid_frame accepts 0x48");
    raw[5] = 0x54;
    CHECK(rf_is_valid_frame(raw, sizeof(raw)) == 0, "rf_is_valid_frame rejects 0x54");

    /* 2. UTF-8 boundary cutting. */
    const char *utf8 = "aaaaaaaaaaaaaaaaaaaaa\xc5\x82"; /* 21 'a' + 2-byte 'ł' (23 bytes) */
    CHECK(rf_np_utf8_cut(utf8, 22) == 21, "utf8_cut does not split multi-byte char");
    CHECK(rf_np_utf8_cut("hello", 22) == 5, "utf8_cut keeps short ascii");

    /* 3. Cover hex parsing. */
    uint8_t hb[8];
    CHECK(rf_np_parse_hex8("0123456789abcdef", hb) == 1 && hb[0] == 0x01 && hb[7] == 0xef, "parse_hex8 valid");
    CHECK(rf_np_parse_hex8("0123456789ABCDEF", hb) == 0, "parse_hex8 rejects uppercase");
    CHECK(rf_np_parse_hex8("0123", hb) == 0, "parse_hex8 rejects short");

    /* 4. Parse snapshot & build ordered text+META / TIME / clear payloads. */
    const char *json =
        "{\"ok\":true,\"activity\":\"10\",\"device\":\"sonos_living\",\"position\":42,"
        "\"state\":{\"playing\":\"playing\",\"title\":\"Teardrop\",\"artist\":\"Massive Attack\","
        "\"app\":\"Spotify\",\"volume\":0.65,\"muted\":true,\"shuffle\":true,\"repeat\":\"all\","
        "\"duration\":331,\"coverHash\":\"deadbeef01020304\","
        "\"controls\":[\"PlayPause\",\"Next\",\"SeekTo\",\"UnknownCtl\"]}}";
    cJSON *root = cJSON_Parse(json);
    rf_np_state_t st;
    CHECK(rf_np_parse_snapshot(root, 10000, &st) == 1, "parse_snapshot ok");
    cJSON_Delete(root);
    CHECK(st.has_session == 1 && st.state == RF_NP_PLAYING, "state playing");
    CHECK(st.repeat == RF_NP_REPEAT_ALL, "repeat all");
    CHECK((st.flags & (RF_NP_F_SHUFFLE_KNOWN | RF_NP_F_SHUFFLE_ON | RF_NP_F_VOLUME | RF_NP_F_MUTED | RF_NP_F_COVER)) ==
          (RF_NP_F_SHUFFLE_KNOWN | RF_NP_F_SHUFFLE_ON | RF_NP_F_VOLUME | RF_NP_F_MUTED | RF_NP_F_COVER), "flags set");
    CHECK(st.volume == 65, "volume rounded to 65");
    CHECK(st.controls == (MC_BIT(MC_PLAY_PAUSE) | MC_BIT(MC_NEXT) | MC_BIT(MC_SEEK_TO)), "controls mask");
    CHECK(strcmp(st.dev_short, "sono") == 0, "4-byte shortened device id");
    CHECK(rf_np_extrapolate(&st, 15500) == 47, "extrapolate +5 s");
    CHECK(rf_np_extrapolate(&st, 999999) == 331, "extrapolate clamped to duration");

    uint8_t payloads[6][25];
    int n = rf_np_build_payloads(&st, 7, 10000, 0, 0, 0, payloads);
    CHECK(n == 4, "title + artist + app + META = 4 payloads");
    CHECK(payloads[0][0] == RF_NP_PART_TITLE && payloads[0][1] == 7, "part 0 title");
    CHECK(payloads[1][0] == RF_NP_PART_ARTIST && payloads[1][1] == 7, "part 1 artist");
    CHECK(payloads[2][0] == RF_NP_PART_APP && payloads[2][1] == 7, "part 2 app");
    CHECK(payloads[3][0] == RF_NP_PART_META && payloads[3][1] == 7, "part 3 META last");
    CHECK((payloads[3][7] & (RF_NP_F_VOLUME | RF_NP_F_MUTED)) == 0, "volume bits stripped when not volume device");
    CHECK(payloads[3][17] == 0xde && payloads[3][24] == 0x04, "cover hash bytes in order");

    n = rf_np_build_payloads(&st, 7, 12000, 1, 0, 1, payloads);
    CHECK(n == 1 && payloads[0][0] == RF_NP_PART_TIME, "time-only payload");
    CHECK((payloads[0][3] & RF_NP_F_COVER) == 0, "TIME clears cover bit");
    CHECK((payloads[0][3] & (RF_NP_F_VOLUME | RF_NP_F_MUTED)) == (RF_NP_F_VOLUME | RF_NP_F_MUTED), "TIME includes volume when owned");
    CHECK(payloads[0][4] == 65, "TIME volume 65");
    CHECK(payloads[0][5] == 44, "TIME elapsed extrapolated to 44");

    n = rf_np_build_payloads(&st, 0, 12000, 1, 1, 0, payloads);
    CHECK(n == 1 && payloads[0][0] == RF_NP_PART_META && payloads[0][2] == RF_NP_STOPPED, "force_clear sends META state 0");

    /* 5. Watch tracker (2nd sync request within 2 s until 3 s without). */
    rf_np_watch_slot_t ws = {0};
    CHECK(rf_np_watch_step(&ws, 1000, 1, 1) == 0, "first sync request does not watch");
    CHECK(rf_np_watch_step(&ws, 2500, 1, 1) == 1, "second sync request within 2 s starts watch");
    CHECK(rf_np_watch_step(&ws, 5000, 0, 1) == 1, "watch stays active within 3 s");
    CHECK(rf_np_watch_step(&ws, 6000, 0, 1) == 0, "watch stops after 3 s without sync");

    /* 6. 0x48 event counter dedupe & HTTP->ACK mapping. */
    rf_np_dedupe_t dd = {0};
    uint8_t ds = 0;
    CHECK(rf_np_dedupe_begin(&dd, 0, &ds) == -1, "counter 0 rejected");
    CHECK(rf_np_dedupe_begin(&dd, 1, &ds) == 0, "counter 1 accepted");
    CHECK(rf_np_dedupe_begin(&dd, 1, &ds) == 2, "counter 1 while pending suppressed");
    rf_np_dedupe_finish(&dd, 1, RF_MC_ACK_OK);
    CHECK(rf_np_dedupe_begin(&dd, 1, &ds) == 1 && ds == RF_MC_ACK_OK, "counter 1 repeat returns saved status");
    rf_np_dedupe_on_version_report(&dd);
    CHECK(rf_np_dedupe_begin(&dd, 1, &ds) == 0, "counter 1 fresh after VERSION_REPORT");

    CHECK(rf_np_map_http_ack(200) == RF_MC_ACK_OK, "HTTP 200 -> 0x00");
    CHECK(rf_np_map_http_ack(400) == RF_MC_ACK_UNSUPPORTED, "HTTP 400 -> 0x02");
    CHECK(rf_np_map_http_ack(404) == RF_MC_ACK_UNSUPPORTED, "HTTP 404 -> 0x02");
    CHECK(rf_np_map_http_ack(409) == RF_MC_ACK_UNSUPPORTED, "HTTP 409 -> 0x02");
    CHECK(rf_np_map_http_ack(503) == RF_MC_ACK_UNAVAILABLE, "HTTP 503 -> 0x03");

    /* 7. Review #1: rf_ack_is_stream_only routes ICON_START ACK to rf_send_frame_acked(),
     * while chunk stream ACKs stay stream-only. */
    uint8_t ack_p[25] = {0};
    ack_p[4] = RF_PUSH_STREAMED;
    ack_p[5] = RF_ICON_TYPE_MEDIA_COVER;
    CHECK(!rf_ack_is_stream_only(ack_p), "ICON_START ACK (payload[5]=3) completes rf_send_frame_acked()");
    ack_p[5] = 0;
    CHECK(rf_ack_is_stream_only(ack_p), "chunk stream ACK (payload[5]=0) stays stream-only");
    ack_p[4] = 0;
    CHECK(!rf_ack_is_stream_only(ack_p), "plain ACK completes rf_send_frame_acked()");

    /* 8. Review #3: rf_now_playing_poll() with nothing playing sends META state 0 ONCE,
     * then stays quiet across 30 seconds of polling. */
    rf_now_playing_reset_for_tests();
    memset(g_paired_remotes, 0, sizeof(g_paired_remotes));
    memset(g_remote_versions, 0, sizeof(g_remote_versions));
    g_paired_remotes[0].active = true;
    g_remote_versions[0].caps = RF_CAP_NOW_PLAYING;
    g_test_now_ms = 5000;
    g_np_frames_sent = 0;
    g_last_np_state = 0xFF;
    cJSON *empty_np = cJSON_Parse("{\"ok\":true,\"activity\":\"-1\",\"device\":null,\"position\":null,\"state\":null}");
    CHECK(rf_now_playing_set_json(empty_np) == 0, "set empty now-playing snapshot");
    cJSON_Delete(empty_np);
    rf_now_playing_poll();
    for (int w = 0; w < 50 && g_np_frames_sent == 0; w++) usleep(5000);
    usleep(30000); /* let worker mark cleared_once + known */
    CHECK(g_np_frames_sent == 1 && g_last_np_state == RF_NP_STOPPED,
          "initial idle poll sends META state 0 once");
    for (int s = 1; s <= 30; s++) {
        g_test_now_ms += 1000ULL;
        rf_now_playing_poll();
        usleep(2000);
    }
    CHECK(g_np_frames_sent == 1, "idle poll sends zero extra frames over 30 s");

    /* 9. Review #4: multi-window cover advance keeps base on contig==base (lost first chunk)
     * and recovers cleanly with zero holes. */
    {
        uint16_t base = 0, out_base = 0;
        int retries = 0;
        /* Window 1 (0..14): chunk 0 dropped -> remote replies contig=0 */
        CHECK(rf_np_cover_advance(base, 40, 1, 0, &out_base, &retries) == 0 &&
              out_base == 0 && retries == 1, "lost chunk 0 keeps base=0 and counts retry 1");
        /* Retry window 1 succeeds -> remote replies contig=15 */
        CHECK(rf_np_cover_advance(out_base, 40, 1, 15, &out_base, &retries) == 1 &&
              out_base == 15 && retries == 0, "window 1 retry advances base=15, resets retries");
        /* Window 2 (15..29): chunk 15 dropped -> remote replies contig=15 */
        CHECK(rf_np_cover_advance(out_base, 40, 1, 15, &out_base, &retries) == 0 &&
              out_base == 15 && retries == 1, "lost chunk 15 keeps base=15 and counts retry 1");
        /* Two more failures hit cap (-1) */
        CHECK(rf_np_cover_advance(out_base, 40, 0, 0, &out_base, &retries) == 0 && retries == 2,
              "timeout increments retries to 2");
        CHECK(rf_np_cover_advance(out_base, 40, 1, 15, &out_base, &retries) == -1 && retries == 3,
              "third stuck window aborts (-1)");
        /* Fresh retry from 15 succeeds through 40 */
        retries = 0;
        CHECK(rf_np_cover_advance(out_base, 40, 1, 30, &out_base, &retries) == 1 && out_base == 30,
              "window 2 advances to 30");
        CHECK(rf_np_cover_advance(out_base, 40, 1, 40, &out_base, &retries) == 1 && out_base == 40,
              "window 3 advances to 40");
    }

    /* 10. Review #5: cover failure backoff (5 s, 15 s, stop after 3) and reset on new hash. */
    {
        rf_np_cover_retry_t cr = {0};
        const char *h1 = "1111111111111111";
        const char *h2 = "2222222222222222";
        CHECK(rf_np_cover_should_try(&cr, h1, 1000) == 1, "fresh cover tries immediately");
        rf_np_cover_note_result(&cr, h1, 0, 1000);
        CHECK(rf_np_cover_should_try(&cr, h1, 1200) == 0, "no immediate retry at +200 ms");
        CHECK(rf_np_cover_should_try(&cr, h1, 5999) == 0, "still in 5 s backoff at 5999 ms");
        CHECK(rf_np_cover_should_try(&cr, h1, 6000) == 1, "retries after 5 s backoff");
        rf_np_cover_note_result(&cr, h1, 0, 6000);
        CHECK(rf_np_cover_should_try(&cr, h1, 20999) == 0, "still in 15 s backoff at 20999 ms");
        CHECK(rf_np_cover_should_try(&cr, h1, 21000) == 1, "retries after 15 s backoff");
        rf_np_cover_note_result(&cr, h1, 0, 21000);
        CHECK(cr.gave_up == 1 && rf_np_cover_should_try(&cr, h1, 9999999) == 0,
              "stops retrying same hash after 3 failures");
        CHECK(rf_np_cover_should_try(&cr, h2, 21001) == 1, "new cover hash resets backoff immediately");
        rf_np_cover_note_result(&cr, h2, 1, 22000);
        CHECK(cr.fail_count == 0 && cr.gave_up == 0, "success clears retry state");
    }

    /* 11. Re-review #2: Track A (title+artist) with 3 lost META ACKs, then Track B (title only).
     * Track B MUST advance gen so the remote never keeps A's title or mixes A's artist with B. */
    {
        rf_now_playing_reset_for_tests();
        memset(g_paired_remotes, 0, sizeof(g_paired_remotes));
        memset(g_remote_versions, 0, sizeof(g_remote_versions));
        g_paired_remotes[0].active = true;
        g_remote_versions[0].caps = RF_CAP_NOW_PLAYING;
        __atomic_store_n(&g_icon_push_active, 0, __ATOMIC_RELEASE);
        test_tx_reset();
        pthread_mutex_lock(&g_tx_mu);
        snprintf(g_act_id, sizeof(g_act_id), "10");
        g_fail_meta_acks = 3;
        pthread_mutex_unlock(&g_tx_mu);
        __atomic_store_n(&g_test_now_ms, 10000ULL, __ATOMIC_RELEASE);

        /* First satisfy the initial force_clear META 0. */
        cJSON *init_a = cJSON_Parse("{\"ok\":true,\"activity\":\"10\",\"device\":\"dev1\",\"position\":0,"
                                    "\"state\":{\"playing\":\"playing\",\"title\":\"Track A\",\"artist\":\"A artist\"}}");
        CHECK(rf_now_playing_set_json(init_a) == 0, "set Track A snapshot");
        cJSON_Delete(init_a);
        /* Let initial META 0 succeed without burning g_fail_meta_acks. */
        pthread_mutex_lock(&g_tx_mu);
        g_fail_meta_acks = 0;
        pthread_mutex_unlock(&g_tx_mu);
        rf_now_playing_poll();
        for (int w = 0; w < 50; w++) {
            pthread_mutex_lock(&g_tx_mu);
            int seen = g_np_frames_sent;
            pthread_mutex_unlock(&g_tx_mu);
            if (seen >= 1) break;
            usleep(5000);
        }
        usleep(30000);

        /* Track A: fail all 3 META ACKs. */
        test_tx_reset();
        pthread_mutex_lock(&g_tx_mu);
        g_fail_meta_acks = 3;
        pthread_mutex_unlock(&g_tx_mu);
        __atomic_store_n(&g_test_now_ms, 12000ULL, __ATOMIC_RELEASE);
        rf_now_playing_poll();
        for (int w = 0; w < 100; w++) {
            pthread_mutex_lock(&g_tx_mu);
            int fm = g_fail_meta_acks;
            pthread_mutex_unlock(&g_tx_mu);
            if (fm == 0) break;
            usleep(5000);
        }
        usleep(30000);
        pthread_mutex_lock(&g_tx_mu);
        int a_len = g_np_log_len;
        uint8_t a_gen = 0;
        int a_has_meta = 0;
        for (int i = 0; i < a_len; i++) {
            if (g_np_log_part[i] == RF_NP_PART_META) { a_gen = g_np_log_gen[i]; a_has_meta = 1; }
        }
        pthread_mutex_unlock(&g_tx_mu);
        CHECK(a_has_meta == 1, "Track A sent META (ACKs lost)");

        /* Wake slot from silent with a sync request, then switch to Track B (no artist). */
        rf_now_playing_on_sync_request(1);
        test_tx_reset();
        cJSON *tb = cJSON_Parse("{\"ok\":true,\"activity\":\"10\",\"device\":\"dev1\",\"position\":0,"
                                "\"state\":{\"playing\":\"playing\",\"title\":\"Track B\"}}");
        CHECK(rf_now_playing_set_json(tb) == 0, "set Track B snapshot");
        cJSON_Delete(tb);
        __atomic_store_n(&g_test_now_ms, 14000ULL, __ATOMIC_RELEASE);
        rf_now_playing_poll();
        for (int w = 0; w < 100; w++) {
            pthread_mutex_lock(&g_tx_mu);
            int seen = g_last_np_state;
            pthread_mutex_unlock(&g_tx_mu);
            if (seen == RF_NP_PLAYING) break;
            usleep(5000);
        }
        usleep(30000);
        pthread_mutex_lock(&g_tx_mu);
        int b_len = g_np_log_len;
        uint8_t b_gen = 0;
        int b_has_artist = 0, b_has_title = 0, b_has_meta = 0;
        for (int i = 0; i < b_len; i++) {
            if (g_np_log_part[i] == RF_NP_PART_TITLE) b_has_title = 1;
            if (g_np_log_part[i] == RF_NP_PART_ARTIST || g_np_log_part[i] == RF_NP_PART_ARTIST2) b_has_artist = 1;
            if (g_np_log_part[i] == RF_NP_PART_META) { b_gen = g_np_log_gen[i]; b_has_meta = 1; }
        }
        pthread_mutex_unlock(&g_tx_mu);
        CHECK(b_has_title && b_has_meta && !b_has_artist, "Track B sends title+META with no artist");
        CHECK(b_gen == (uint8_t)(a_gen + 1), "Track B increments gen after Track A's lost META");
    }

    /* 12. Re-review #3, #4, #5:
     * - same-cover volume/pause/seek updates do NOT abort an in-flight cover
     * - rf_icon_push_active() prevents starting a new cover
     * - aborting a cover while radio_taken() is true does NOT call rf_set_power_mode(RF_PM_ACTIVE) */
    {
        mkdir(RF_MEDIA_COVER_CACHE_DIR, 0755);
        const char *ch1 = "aabbccddeeff0011";
        char cpath[128];
        snprintf(cpath, sizeof(cpath), "%s/%s.png", RF_MEDIA_COVER_CACHE_DIR, ch1);
        FILE *cf = fopen(cpath, "wb");
        if (cf) {
            uint8_t dummy[66];
            memset(dummy, 0x42, sizeof(dummy));
            fwrite(dummy, 1, sizeof(dummy), cf);
            fclose(cf);
        }

        rf_now_playing_reset_for_tests();
        memset(g_paired_remotes, 0, sizeof(g_paired_remotes));
        memset(g_remote_versions, 0, sizeof(g_remote_versions));
        g_paired_remotes[0].active = true;
        g_remote_versions[0].caps = RF_CAP_NOW_PLAYING;
        test_tx_reset();
        pthread_mutex_lock(&g_tx_mu);
        snprintf(g_act_id, sizeof(g_act_id), "10");
        pthread_mutex_unlock(&g_tx_mu);

        /* Enable watch (2 sync requests within 2 s) and block covers via rf_icon_push_active. */
        __atomic_store_n(&g_icon_push_active, 1, __ATOMIC_RELEASE);
        __atomic_store_n(&g_test_now_ms, 20000ULL, __ATOMIC_RELEASE);
        rf_now_playing_on_sync_request(1);
        __atomic_store_n(&g_test_now_ms, 20500ULL, __ATOMIC_RELEASE);
        rf_now_playing_on_sync_request(1);
        cJSON *cv = cJSON_Parse("{\"ok\":true,\"activity\":\"10\",\"device\":\"dev1\",\"position\":10,"
                                "\"state\":{\"playing\":\"playing\",\"title\":\"CoverSong\",\"volume\":0.5,"
                                "\"coverHash\":\"aabbccddeeff0011\"}}");
        CHECK(rf_now_playing_set_json(cv) == 0, "set cover snapshot");
        cJSON_Delete(cv);
        rf_now_playing_poll();
        usleep(30000);
        pthread_mutex_lock(&g_tx_mu);
        int cs_blocked = g_cover_start_seen;
        pthread_mutex_unlock(&g_tx_mu);
        CHECK(cs_blocked == 0, "no cover starts while rf_icon_push_active() is true");

        /* Release icon push, let initial META 0 + full META settle. */
        __atomic_store_n(&g_icon_push_active, 0, __ATOMIC_RELEASE);
        __atomic_store_n(&g_test_now_ms, 21000ULL, __ATOMIC_RELEASE);
        rf_now_playing_poll(); /* force_clear */
        for (int w = 0; w < 50; w++) {
            pthread_mutex_lock(&g_tx_mu);
            int np = g_np_frames_sent;
            pthread_mutex_unlock(&g_tx_mu);
            if (np >= 1) break;
            usleep(5000);
        }
        usleep(20000);
        __atomic_store_n(&g_test_now_ms, 22500ULL, __ATOMIC_RELEASE);
        rf_now_playing_poll(); /* Track META */
        for (int w = 0; w < 50; w++) {
            pthread_mutex_lock(&g_tx_mu);
            int st_seen = g_last_np_state;
            pthread_mutex_unlock(&g_tx_mu);
            if (st_seen == RF_NP_PLAYING) break;
            usleep(5000);
        }
        usleep(20000);
        /* Keep watch alive and trigger cover transfer. */
        rf_now_playing_on_sync_request(1);
        __atomic_store_n(&g_test_now_ms, 24000ULL, __ATOMIC_RELEASE);
        rf_now_playing_poll();
        for (int w = 0; w < 50; w++) {
            pthread_mutex_lock(&g_tx_mu);
            int cs = g_cover_chunk_seen;
            pthread_mutex_unlock(&g_tx_mu);
            if (cs >= 3) break;
            usleep(5000);
        }
        /* Post a volume update with the SAME coverHash; cover must NOT abort. */
        cJSON *vol = cJSON_Parse("{\"ok\":true,\"activity\":\"10\",\"device\":\"dev1\",\"position\":11,"
                                 "\"state\":{\"playing\":\"paused\",\"title\":\"CoverSong\",\"volume\":0.6,"
                                 "\"coverHash\":\"aabbccddeeff0011\"}}");
        CHECK(rf_now_playing_set_json(vol) == 0, "post same-cover volume/pause update");
        cJSON_Delete(vol);
        /* Deliver stream ACK for all 3 chunks (66 bytes / 22 = 3). */
        uint8_t sack[25] = {0};
        sack[2] = 3;
        sack[4] = RF_PUSH_STREAMED;
        rf_now_playing_note_stream_ack(1, sack);
        for (int w = 0; w < 50; w++) {
            pthread_mutex_lock(&g_tx_mu);
            int ce = g_cover_end_seen;
            pthread_mutex_unlock(&g_tx_mu);
            if (ce >= 1) break;
            usleep(10000);
        }
        pthread_mutex_lock(&g_tx_mu);
        int cs1 = g_cover_start_seen, ce1 = g_cover_end_seen;
        pthread_mutex_unlock(&g_tx_mu);
        if (!(cs1 == 1 && ce1 == 1)) fprintf(stderr, "DEBUG cs1=%d ce1=%d\n", cs1, ce1);
        CHECK(cs1 == 1 && ce1 == 1, "same-cover state update does not abort/restart cover stream");

        /* Now start a second cover and preempt it with rf_icon_push_active() + abort_cover_wait():
         * ICON_END must not be sent, and RF_PM_ACTIVE MUST be restored because the custom icon
         * push has not started yet and enters RF_PM_TRANSFER itself if it needs it. */
        const char *ch2 = "2233445566778899";
        char cpath2[128];
        snprintf(cpath2, sizeof(cpath2), "%s/%s.png", RF_MEDIA_COVER_CACHE_DIR, ch2);
        cf = fopen(cpath2, "wb");
        if (cf) {
            uint8_t dummy[66];
            memset(dummy, 0x55, sizeof(dummy));
            fwrite(dummy, 1, sizeof(dummy), cf);
            fclose(cf);
        }
        test_tx_reset();
        cJSON *cv2 = cJSON_Parse("{\"ok\":true,\"activity\":\"10\",\"device\":\"dev1\",\"position\":12,"
                                 "\"state\":{\"playing\":\"playing\",\"title\":\"CoverSong2\","
                                 "\"coverHash\":\"2233445566778899\"}}");
        CHECK(rf_now_playing_set_json(cv2) == 0, "set second cover snapshot");
        cJSON_Delete(cv2);
        rf_now_playing_on_sync_request(1);
        __atomic_store_n(&g_test_now_ms, 26000ULL, __ATOMIC_RELEASE);
        rf_now_playing_poll(); /* META for CoverSong2 */
        usleep(40000);
        rf_now_playing_on_sync_request(1);
        __atomic_store_n(&g_test_now_ms, 27500ULL, __ATOMIC_RELEASE);
        rf_now_playing_poll(); /* starts cover 2 */
        for (int w = 0; w < 50; w++) {
            pthread_mutex_lock(&g_tx_mu);
            int ch = g_cover_chunk_seen;
            pthread_mutex_unlock(&g_tx_mu);
            if (ch >= 1) break;
            usleep(5000);
        }
        __atomic_store_n(&g_icon_push_active, 1, __ATOMIC_RELEASE);
        rf_now_playing_abort_cover_wait(1000);
        pthread_mutex_lock(&g_tx_mu);
        int pm_act = g_pm_active_calls, ce2 = g_cover_end_seen;
        pthread_mutex_unlock(&g_tx_mu);
        CHECK(pm_act == 1 && ce2 == 0, "icon-push-only preemption skips ICON_END and restores RF_PM_ACTIVE");
        __atomic_store_n(&g_icon_push_active, 0, __ATOMIC_RELEASE);

        /* Start a third cover and preempt it with is_ota_busy(): RF_PM_ACTIVE MUST NOT be called. */
        const char *ch3 = "33445566778899aa";
        char cpath3[128];
        snprintf(cpath3, sizeof(cpath3), "%s/%s.png", RF_MEDIA_COVER_CACHE_DIR, ch3);
        cf = fopen(cpath3, "wb");
        if (cf) {
            uint8_t dummy[66];
            memset(dummy, 0x66, sizeof(dummy));
            fwrite(dummy, 1, sizeof(dummy), cf);
            fclose(cf);
        }
        test_tx_reset();
        cJSON *cv3 = cJSON_Parse("{\"ok\":true,\"activity\":\"10\",\"device\":\"dev1\",\"position\":13,"
                                 "\"state\":{\"playing\":\"playing\",\"title\":\"CoverSong3\","
                                 "\"coverHash\":\"33445566778899aa\"}}");
        CHECK(rf_now_playing_set_json(cv3) == 0, "set third cover snapshot");
        cJSON_Delete(cv3);
        rf_now_playing_on_sync_request(1);
        __atomic_store_n(&g_test_now_ms, 29000ULL, __ATOMIC_RELEASE);
        rf_now_playing_poll(); /* META for CoverSong3 */
        usleep(40000);
        rf_now_playing_on_sync_request(1);
        __atomic_store_n(&g_test_now_ms, 30500ULL, __ATOMIC_RELEASE);
        rf_now_playing_poll(); /* starts cover 3 */
        for (int w = 0; w < 50; w++) {
            pthread_mutex_lock(&g_tx_mu);
            int ch = g_cover_chunk_seen;
            pthread_mutex_unlock(&g_tx_mu);
            if (ch >= 1) break;
            usleep(5000);
        }
        __atomic_store_n(&g_ota_busy, 1, __ATOMIC_RELEASE);
        rf_now_playing_abort_cover_wait(1000);
        pthread_mutex_lock(&g_tx_mu);
        int pm_act3 = g_pm_active_calls, ce3 = g_cover_end_seen;
        pthread_mutex_unlock(&g_tx_mu);
        CHECK(pm_act3 == 0 && ce3 == 0, "OTA preemption skips ICON_END and does not drop RF_PM_ACTIVE");
        __atomic_store_n(&g_ota_busy, 0, __ATOMIC_RELEASE);

        unlink(cpath);
        unlink(cpath2);
        unlink(cpath3);
    }

    printf("[+] test_rf_now_playing: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
