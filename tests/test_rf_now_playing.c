/* Unit tests for hub_rf Now Playing helpers (docs/NOW_PLAYING_DESIGN.md sections 5-7). */
#include "../payload/source/rf_now_playing.h"
#include "../payload/source/rf_proto.h"
#include "../payload/source/media_control.h"
#include "../payload/source/rf_spi.h"
#include "../payload/source/rf_keymap.h"
#include "../payload/source/rf_config_push.h"
#include "../payload/source/rf_plugin.h"
#include "../payload/source/rf_blob.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

bool is_ota_busy(void) { return false; }
bool rf_plugin_busy(void) { return false; }
bool rf_blob_busy(void) { return false; }
bool rf_config_push_active(void) { return false; }
bool rf_keymap_volume_device(uint8_t slot, const char *act_id, char *out, size_t sz) {
    (void)slot; (void)act_id; (void)out; (void)sz;
    return false;
}
void get_current_activity(char *out, size_t sz) { snprintf(out, sz, "-1"); }
uint64_t get_monotonic_ms(void) { return 1000; }
int rf_send_frame(rf_frame_t *f) { (void)f; return 0; }
int rf_send_frame_acked(rf_frame_t *f, int timeout_ms) { (void)f; (void)timeout_ms; return 0; }
int rf_set_power_mode(uint8_t mode) { (void)mode; return 0; }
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
    raw[5] = 0x52;
    CHECK(rf_is_valid_frame(raw, sizeof(raw)) == 0, "rf_is_valid_frame rejects 0x52");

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

    printf("[+] test_rf_now_playing: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
