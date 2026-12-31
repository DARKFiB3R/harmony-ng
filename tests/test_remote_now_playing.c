/* Unit tests for remote Now Playing receiver, folding, activity clear, and 0x48 sender. */
#include "../payload/source/remote/remote_state.h"
#include "../payload/source/remote/remote_ui.h"
#include "../payload/source/remote/remote_rf.h"
#include "../payload/source/remote/remote_rf_ota.h"
#include "../payload/source/media_control.h"

#include <stdio.h>
#include <string.h>

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL line %d: %s\n", __LINE__, msg); } \
} while (0)

/* Link wraps for get_monotonic_ms and rf_send_frame (real remote_rf_sync.c + remote_ui_now_playing.c). */
static uint64_t g_now_ms = 1000;
static int g_tx_count = 0;
static rf_frame_t g_last_tx;

uint64_t __wrap_get_monotonic_ms(void) { return g_now_ms; }
int __wrap_rf_send_frame(rf_frame_t *f) { g_tx_count++; g_last_tx = *f; return 0; }

/* Include only the pure Now Playing implementation symbols directly by copying the narrow contract test?
 * Better: link a real standalone check against the remote_state + extracted helper symbols. */
#define TEST_REMOTE_NP_DIRECT 1

static uint32_t utf8_next_cp_t(const unsigned char **pp) {
    const unsigned char *p = *pp;
    if (*p == 0) return 0;
    if (*p < 0x80) { *pp = p + 1; return *p; }
    if ((*p & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80) {
        *pp = p + 2;
        return ((uint32_t)(p[0] & 0x1F) << 6) | (uint32_t)(p[1] & 0x3F);
    }
    if ((*p & 0xF0) == 0xE0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) {
        *pp = p + 3;
        return ((uint32_t)(p[0] & 0x0F) << 12) | ((uint32_t)(p[1] & 0x3F) << 6) | (uint32_t)(p[2] & 0x3F);
    }
    *pp = p + 1;
    return 0xFFFD;
}

static void mk_frame(rf_frame_t *f, uint8_t part, uint8_t gen, const uint8_t *rest, size_t len) {
    uint8_t p[25] = {0};
    p[0] = part;
    p[1] = gen;
    if (rest && len) memcpy(&p[2], rest, len > 23 ? 23 : len);
    rf_build_frame(f, 1, RF_MSG_NOW_PLAYING, 1, RF_FLAG_ACK_REQ, p, 25);
}

static void mk_text(rf_frame_t *f, uint8_t part, uint8_t gen, const char *s) {
    uint8_t rest[23] = {0};
    size_t n = strlen(s);
    if (n > 22) n = 22;
    rest[0] = (uint8_t)n;
    memcpy(&rest[1], s, n);
    mk_frame(f, part, gen, rest, 1 + n);
}

int main(void) {
    (void)utf8_next_cp_t;
    rf_np_reset_for_tests();
    g_remote_slot = 1;
    g_rf_device_count = 1;
    snprintf(g_rf_devices[0].id, sizeof(g_rf_devices[0].id), "7");
    snprintf(g_rf_devices[0].name, sizeof(g_rf_devices[0].name), "Living Room Sonos");

    /* 1. Text folding (Latin Extended-A + typographic quotes/dashes/ellipsis). */
    char buf[64];
    rf_np_fold_text(buf, sizeof(buf), "\xc5\x82\xc3\xb3" "d\xc5\xba \xe2\x80\x94 \xe2\x80\x9c" "Hi\xe2\x80\x9d\xe2\x80\xa6");
    CHECK(strcmp(buf, "l\xc3\xb3" "dz - \"Hi\"...") == 0, "fold Latin Ext-A and punctuation");
    CHECK(rf_np_has_unrenderable("Teardrop") == 0, "ASCII renderable");
    CHECK(rf_np_has_unrenderable("\xd0\x9f\xd1\x80\xd0\xb8\xd0\xb2\xd0\xb5\xd1\x82") == 1, "Cyrillic unrenderable");

    /* 2. Staging buffer + META commits text and meta together; same gen keeps text. */
    rf_frame_t f;
    mk_text(&f, RF_NP_PART_TITLE, 5, "Teardrop");
    rf_handle_now_playing_frame(&f);
    mk_text(&f, RF_NP_PART_ARTIST, 5, "Massive Attack");
    rf_handle_now_playing_frame(&f);
    mk_text(&f, RF_NP_PART_APP, 5, "Spotify");
    rf_handle_now_playing_frame(&f);
    CHECK(g_now_playing.state == RF_NP_STOPPED, "staging does not commit before META");

    uint8_t meta[23] = {0};
    meta[0] = RF_NP_PLAYING | (RF_NP_REPEAT_ALL << 4);
    memcpy(&meta[1], "7\0\0\0", 4);
    meta[5] = RF_NP_F_ELAPSED | RF_NP_F_DURATION | RF_NP_F_COVER;
    meta[6] = 0;
    meta[7] = (uint8_t)(MC_BIT(MC_PLAY_PAUSE) | MC_BIT(MC_NEXT));
    meta[9] = 42;
    meta[12] = 75; meta[13] = 1; /* 331 s */
    meta[15] = 0xab; meta[22] = 0xcd;
    mk_frame(&f, RF_NP_PART_META, 5, meta, sizeof(meta));
    rf_handle_now_playing_frame(&f);
    CHECK(g_now_playing.state == RF_NP_PLAYING, "META commits playing state");
    CHECK(strcmp(g_now_playing.title, "Teardrop") == 0, "title committed");
    CHECK(strcmp(g_now_playing.artist, "Massive Attack") == 0, "artist committed");
    CHECK(g_now_playing.elapsed_s == 42 && g_now_playing.duration_s == 331, "times committed");
    CHECK(strncmp(g_now_playing.cover_hex, "ab", 2) == 0, "cover hex formatted");

    /* TIME with mismatched gen is ignored; matching gen updates time & state. */
    uint8_t tm[23] = {0};
    tm[0] = RF_NP_PAUSED;
    tm[1] = RF_NP_F_ELAPSED;
    tm[3] = 99;
    mk_frame(&f, RF_NP_PART_TIME, 6, tm, sizeof(tm));
    rf_handle_now_playing_frame(&f);
    CHECK(g_now_playing.state == RF_NP_PLAYING && g_now_playing.elapsed_s == 42, "TIME mismatched gen ignored");
    mk_frame(&f, RF_NP_PART_TIME, 5, tm, sizeof(tm));
    rf_handle_now_playing_frame(&f);
    CHECK(g_now_playing.state == RF_NP_PAUSED && g_now_playing.elapsed_s == 99, "TIME matching gen applied");

    /* Activity sync "-1" with 0x02/0x03 keeps session; 0x00/0x01 clears it. */
    rf_np_on_activity_sync("-1", RF_ACT_SYNC_STARTING);
    CHECK(g_now_playing.state == RF_NP_PAUSED, "-1 STARTING does not clear");
    rf_np_on_activity_sync("-1", RF_ACT_SYNC_QUERY_SWITCHING);
    CHECK(g_now_playing.state == RF_NP_PAUSED, "-1 QUERY_SWITCHING does not clear");
    rf_np_on_activity_sync("-1", RF_ACT_SYNC_COMPLETE);
    CHECK(g_now_playing.state == RF_NP_STOPPED && g_now_playing.title[0] == '\0', "-1 COMPLETE clears session");

    /* 3. Unrenderable title falls back to app; unrenderable artist omitted. */
    mk_text(&f, RF_NP_PART_TITLE, 9, "\xd0\x9f\xd1\x80\xd0\xb8\xd0\xb2\xd0\xb5\xd1\x82");
    rf_handle_now_playing_frame(&f);
    mk_text(&f, RF_NP_PART_ARTIST, 9, "\xd0\x9c\xd0\xb8\xd1\x80");
    rf_handle_now_playing_frame(&f);
    mk_text(&f, RF_NP_PART_APP, 9, "Spotify");
    rf_handle_now_playing_frame(&f);
    mk_frame(&f, RF_NP_PART_META, 9, meta, sizeof(meta));
    rf_handle_now_playing_frame(&f);
    CHECK(strcmp(g_now_playing.title, "Spotify") == 0, "unrenderable title falls back to app");
    CHECK(g_now_playing.artist[0] == '\0', "unrenderable artist omitted");

    /* 4. 0x48 sender: one in flight, counter starts at 1, retry at 300 ms, error on non-zero ACK. */
    g_tx_count = 0;
    CHECK(rf_send_media_control(MC_NEXT, 0, 0) == 0 && g_tx_count == 1, "first 0x48 sent");
    CHECK(g_last_tx.msg_type == RF_MSG_MEDIA_CONTROL && g_last_tx.payload[10] == 1, "counter starts at 1");
    CHECK(rf_send_media_control(MC_PREVIOUS, 0, 0) == -1, "second 0x48 blocked while one in flight");
    g_now_ms += 300;
    rf_np_tick_control(g_now_ms);
    CHECK(g_tx_count == 2, "retry sent after 300 ms");
    rf_np_note_control_ack(g_last_tx.seq, RF_MC_ACK_UNSUPPORTED);
    CHECK(g_now_playing.cmd_failed == true, "non-zero ACK flags cmd_failed");
    CHECK(rf_send_media_control(MC_PLAY_PAUSE, 0, 0) == 0 && g_last_tx.payload[10] == 2, "counter increments to 2");

    /* 5. Review #1 & #2: type-3 cover ICON_START ACK uses payload[4]=RF_PUSH_STREAMED and
     * payload[5]=RF_ICON_TYPE_MEDIA_COVER (so rf_main delivers it to rf_send_frame_acked),
     * and remote_cover_stream_tick() ends the stream after 3 s quiet. */
    {
        uint8_t sp[25] = {0};
        sp[0] = RF_ICON_TYPE_MEDIA_COVER;
        sp[1] = 22; /* 1 chunk */
        sp[3] = 1;
        memcpy(&sp[5], "deadbeef01020304", 16);
        rf_frame_t ist;
        rf_build_frame(&ist, 1, RF_MSG_ICON_START, 42, RF_FLAG_ACK_REQ, sp, 25);
        g_tx_count = 0;
        CHECK(handle_icon_frame(&ist), "handle_icon_frame takes type-3 ICON_START");
        CHECK(g_tx_count == 1 && g_last_tx.msg_type == RF_MSG_ACK &&
              g_last_tx.payload[1] == RF_ICON_STATUS_OK &&
              g_last_tx.payload[4] == RF_PUSH_STREAMED &&
              g_last_tx.payload[5] == RF_ICON_TYPE_MEDIA_COVER &&
              !rf_ack_is_stream_only(g_last_tx.payload),
              "ICON_START ACK carries RF_PUSH_STREAMED + type-3 marker and wakes rf_send_frame_acked()");
        CHECK(remote_cover_stream_active(), "cover stream active after ICON_START");
        remote_cover_stream_tick(g_now_ms + 2900);
        CHECK(remote_cover_stream_active(), "cover stream stays active at +2.9 s");
        remote_cover_stream_tick(g_now_ms + 3000);
        CHECK(!remote_cover_stream_active(), "cover stream watchdog ends stream at +3.0 s");

        /* Re-review #6: late chunk / ICON_END after watchdog close are safely ignored. */
        uint8_t cp[25] = {0};
        cp[2] = 10;
        rf_frame_t chk;
        rf_build_frame(&chk, 1, RF_MSG_ICON_CHUNK, 43, RF_FLAG_STREAM | RF_FLAG_ACK_REQ, cp, 13);
        g_tx_count = 0;
        CHECK(handle_icon_frame(&chk) && g_tx_count == 0, "late ICON_CHUNK ignored after watchdog close");
        rf_frame_t endf;
        rf_build_frame(&endf, 1, RF_MSG_ICON_END, 44, RF_FLAG_ACK_REQ, cp, 2);
        CHECK(handle_icon_frame(&endf) && g_tx_count == 0, "late ICON_END ignored after watchdog close");
    }

    printf("[+] test_remote_now_playing: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
