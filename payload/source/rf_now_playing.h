#ifndef HARMONY_RF_NOW_PLAYING_H
#define HARMONY_RF_NOW_PLAYING_H

/*
 * hub_rf Now Playing sender, media_watch slot tracker, RF_MSG_MEDIA_CONTROL (0x48) handler,
 * and streamed album-cover transfer (icon type 3, RF_PM_TRANSFER / RF_FLAG_STREAM).
 * See docs/NOW_PLAYING_DESIGN.md sections 5, 6, and 7.
 */

#include "rf_proto.h"
#include "cJSON.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int has_session;              /* 1 when playing or paused and device non-empty */
    uint8_t state;                /* RF_NP_STOPPED / _PLAYING / _PAUSED */
    uint8_t repeat;               /* RF_NP_REPEAT_* */
    uint8_t flags;                /* RF_NP_F_* */
    uint8_t volume;               /* 0..100 */
    uint16_t controls;            /* bits 0..12 (media_control.h) */
    uint32_t elapsed;             /* seconds */
    uint32_t duration;            /* seconds */
    uint8_t cover_bytes[8];       /* binary 8-byte hash (from 16 lowercase hex chars) */
    char cover_hex[17];           /* 16 lowercase hex chars, or "" */
    char activity[32];
    char device[64];              /* full device id */
    char dev_short[RF_NP_ID_LEN + 1];
    char title[RF_NP_TEXT_MAX + 1];
    char artist[RF_NP_TEXT_MAX + 1];
    char app[RF_NP_APP_MAX + 1];
    uint64_t base_mono_ms;        /* monotonic ms when elapsed was anchored */
} rf_np_state_t;

/* Per-slot sync-request watch tracker (Section 5: 2nd request within 2 s until 3 s without). */
typedef struct {
    uint64_t first_ms;
    uint64_t last_ms;
    int watching;
} rf_np_watch_slot_t;

/* Per-slot RF_MSG_MEDIA_CONTROL (0x48) event counter dedupe (Section 7). */
typedef struct {
    uint8_t last_counter;
    uint8_t last_status;
    int valid;
    int pending;
    int version_reset_hint;       /* next counter==1 after VERSION_REPORT is treated as fresh */
} rf_np_dedupe_t;

/* Pure helpers (unit-tested in tests/test_rf_now_playing.c). */
size_t rf_np_utf8_cut(const char *src, size_t max_bytes);
int rf_np_parse_hex8(const char *hex, uint8_t out[8]);
int rf_np_parse_snapshot(const cJSON *root, uint64_t now_ms, rf_np_state_t *out);
uint32_t rf_np_extrapolate(const rf_np_state_t *st, uint64_t now_ms);
int rf_np_same_track(const rf_np_state_t *a, const rf_np_state_t *b);
int rf_np_time_only_diff(const rf_np_state_t *a, const rf_np_state_t *b, int include_vol);
uint8_t rf_np_map_http_ack(int http_status);
int rf_np_watch_step(rf_np_watch_slot_t *ws, uint64_t now_ms, int is_sync_req, int eligible);
int rf_np_dedupe_begin(rf_np_dedupe_t *d, uint8_t counter, uint8_t *out_status);
void rf_np_dedupe_finish(rf_np_dedupe_t *d, uint8_t counter, uint8_t status);
void rf_np_dedupe_on_version_report(rf_np_dedupe_t *d);

/* Per-slot cover retry/backoff state (stops after 3 failures until hash changes). */
typedef struct {
    char fail_hex[17];
    int fail_count;
    int gave_up;
    uint64_t next_retry_ms;
} rf_np_cover_retry_t;

int rf_np_cover_advance(uint16_t base, uint16_t tot_chunks, int ack_ok, uint16_t contig,
                        uint16_t *out_base, int *retries);
int rf_np_cover_should_try(const rf_np_cover_retry_t *r, const char *hash, uint64_t now_ms);
void rf_np_cover_note_result(rf_np_cover_retry_t *r, const char *hash, int ok, uint64_t now_ms);
void rf_np_cover_retry_reset(rf_np_cover_retry_t *r);

/* Builds the ordered RF_MSG_NOW_PLAYING (0x3F) payloads for a slot update.
 * Returns number of 25-byte payloads written (1..6).
 * If force_clear is 1, writes a single META payload with state RF_NP_STOPPED.
 * If time_only is 1, writes a single TIME payload (0x06). */
int rf_np_build_payloads(const rf_np_state_t *st, uint8_t gen, uint64_t now_ms,
                         int include_volume, int force_clear, int time_only,
                         uint8_t out_payloads[6][25]);

/* Runtime API called by rf_api.c, rf_main.c, and rf_sync.c. */
int rf_now_playing_set_json(const cJSON *root);
cJSON *rf_now_playing_media_watch_json(void);
void rf_now_playing_on_sync_request(uint8_t slot);
void rf_now_playing_on_version_report(uint8_t slot);
void rf_now_playing_on_key(uint8_t slot);
void rf_now_playing_on_activity_change(const char *act_id);
void rf_now_playing_handle_control(const rf_frame_t *f);
void rf_now_playing_note_stream_ack(uint8_t slot, const uint8_t *payload);
void rf_now_playing_abort_cover_wait(int timeout_ms);
void rf_now_playing_poll(void);
void rf_now_playing_reset_for_tests(void);

#ifdef __cplusplus
}
#endif

#endif /* HARMONY_RF_NOW_PLAYING_H */
