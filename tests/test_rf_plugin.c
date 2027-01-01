/* hub_rf's side of remote plugins (payload/source/rf_plugin.c): a control request and its ACK,
 * the plugin list a remote sends back (entries, repeats, the end with the remote's free space),
 * the app state it reports, and which staged package paths hub_rf takes.
 *
 * The radio is a stub: a list request is answered at once with the frames the test sets, as a
 * remote would send them after its ACK. */
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "rf_plugin.h"
#include "rf_proto.h"
#include "rf_state.h"
#include "workers.h"

static int failed;
#define CHECK(c, what) do { if (c) printf("  PASS %s\n", what); else { printf("  FAIL %s (line %d)\n", what, __LINE__); failed++; } } while (0)

/* ---------------------------------------------------------------- what hub_rf would give */

volatile bool g_running = true;
remote_version_t g_remote_versions[MAX_PAIRED_REMOTES];
uint8_t g_tx_seq;
__thread int g_ack_status;
__thread uint8_t g_ack_payload[25];
volatile bool g_config_push_running;

uint64_t get_monotonic_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}
bool is_ota_busy(void) { return false; }
static bool s_blob_busy;
bool rf_blob_busy(void) { return s_blob_busy; } /* rf_blob.c's: an IR blob being sent */
bool is_companion_slot(uint8_t slot) { return slot == 6; }
static int s_messages; /* plugin messages a remote sent, and the last one */
static char s_message[256];
int http_request_local(int port, const char *method, const char *endpoint, const char *json_body, char *resp,
                       size_t resp_len, int timeout_ms) {
    (void)port; (void)method; (void)timeout_ms;
    if (strcmp(endpoint, "/api/rf/plugin-message") == 0) {
        s_messages++;
        snprintf(s_message, sizeof(s_message), "%s", json_body);
    }
    if (resp && resp_len) resp[0] = '\0';
    return 200;
}
int rf_set_power_mode(uint8_t mode) { (void)mode; return 0; }
int rf_wake_remote(uint8_t slot, int attempts) { (void)slot; (void)attempts; return 0; }
bool rf_send_windowed(FILE *f, uint8_t target_slot, const uint8_t *start_ack, uint32_t tot_bytes,
                      void (*progress)(uint32_t sent, uint32_t total),
                      const char *label, char *err, size_t err_sz) {
    (void)f; (void)target_slot; (void)start_ack; (void)tot_bytes; (void)progress; (void)label;
    if (err && err_sz) snprintf(err, err_sz, "no radio in this test");
    return false;
}

static int s_sent;
int rf_send_frame(rf_frame_t *frame) { (void)frame; s_sent++; return 0; }

/* The remote: its answer to the next control request, and the frames it sends after the ACK */
static int s_answer = 0;          /* -1: no ACK at all */
static uint8_t s_status;
static rf_frame_t s_reply[16];
static int s_nreply;
static int s_lost_frame, s_lost_lists; /* this frame of the next so many lists does not arrive */
static rf_frame_t s_last_req;
static volatile bool s_hold, s_on_air; /* its answer waits until the test lets go */
/* A remote whose app ends some launches after it was told to stop */
static bool s_app_remote;
static volatile bool s_app_runs, s_stop_asked;
static volatile int s_launches, s_stops, s_ends_after, s_hold_ms, s_lost_stops;
static char s_asked[256]; /* the apps asked for, in order, each named once in a row */
static void note_launch(const char *id) {
    size_t n = strlen(s_asked), l = strlen(id);
    s_launches++;
    if (n > l && strcmp(&s_asked[n - l], id) == 0 && s_asked[n - l - 1] == ' ') return;
    snprintf(&s_asked[n], sizeof(s_asked) - n, " %s", id);
}
int rf_send_frame_acked(rf_frame_t *frame, int timeout_ms) {
    (void)timeout_ms;
    s_last_req = *frame;
    if (s_hold_ms) usleep(s_hold_ms * 1000);
    while (s_hold) {
        s_on_air = true;
        usleep(1000);
    }
    s_on_air = false;
    if (s_app_remote && frame->payload[0] == RF_PLUGIN_OP_LAUNCH) note_launch((const char *)&frame->payload[2]);
    if (s_app_remote && frame->payload[0] == RF_PLUGIN_OP_STOP) {
        s_stops++;
        if (s_lost_stops > 0 && s_lost_stops--) return -1;
    }
    if (s_answer != 0) return -1;
    if (s_app_remote) {
        s_status = 0;
        if (frame->payload[0] == RF_PLUGIN_OP_STOP) s_stop_asked = true;
        else if (s_app_runs && s_stop_asked && s_ends_after-- <= 0) s_app_runs = false;
        if (frame->payload[0] == RF_PLUGIN_OP_LAUNCH && s_app_runs) s_status = RF_PLUGIN_ERR_BUSY;
    }
    g_ack_status = s_status;
    int lost = frame->payload[0] == RF_PLUGIN_OP_LIST && s_lost_lists > 0 && s_lost_lists-- ? s_lost_frame : -1;
    int less = frame->dev_slot == 2; /* the remote in slot 2 has one plugin less */
    for (int i = less; i < s_nreply; i++) {
        rf_frame_t f = s_reply[i];
        if (less && f.payload[0] == RF_PLUGIN_OP_ENTRY) f.payload[1]--;
        if (less) f.payload[2]--;
        if (i != lost) rf_plugin_note_ctrl(frame->dev_slot, &f);
    }
    return 0;
}

/* ---------------------------------------------------------------- frames */

static void entry(int i, int n, uint8_t type_flags, const char *id, uint8_t a, uint8_t b, uint8_t c) {
    uint8_t p[25] = { RF_PLUGIN_OP_ENTRY, (uint8_t)i, (uint8_t)n, type_flags, a, b, c };
    memcpy(&p[7], id, strlen(id));
    rf_build_frame(&s_reply[s_nreply++], 1, RF_MSG_PLUGIN_CTRL, 0, 0, p, sizeof(p));
}

static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

static void end(int n, uint32_t data_free, uint32_t keep, uint32_t tmp_free, uint32_t tmp_need) {
    uint8_t p[25] = { RF_PLUGIN_OP_LIST_END, 0, (uint8_t)n };
    put32(&p[3], data_free);
    put32(&p[7], keep);
    put32(&p[11], tmp_free);
    put32(&p[15], tmp_need);
    rf_build_frame(&s_reply[s_nreply++], 1, RF_MSG_PLUGIN_CTRL, 0, 0, p, sizeof(p));
}

static void app_remote(bool other_runs, int ends_after) {
    s_app_runs = other_runs;
    s_stop_asked = false;
    s_ends_after = ends_after;
    s_launches = s_stops = 0;
    s_asked[0] = '\0';
}

/* Opens an app and waits until the request is done */
static bool open_and_wait(const char *id, bool other_runs, int ends_after) {
    app_remote(other_runs, ends_after);
    if (!rf_plugin_open_app(1, id)) return false;
    return workers_done(30000);
}

static int s_listed;
static void *list_slot_1(void *arg) {
    rf_plugin_entry_t e[RF_PLUGIN_LIST_MAX];
    (void)arg;
    s_listed = rf_plugin_list(1, e, RF_PLUGIN_LIST_MAX, 10000);
    return NULL;
}

int main(void) {
    rf_plugin_entry_t e[RF_PLUGIN_LIST_MAX];
    rf_plugin_space_t sp;

    /* a control request and its ACK */
    uint8_t st = 0xEE;
    s_status = RF_PLUGIN_ERR_NOT_FOUND;
    CHECK(rf_plugin_ctrl(1, RF_PLUGIN_OP_LAUNCH, RF_PLUGIN_ENTRY_APPS, "snake", &st) == 0 && st == RF_PLUGIN_ERR_NOT_FOUND,
          "a control request gives the remote's status");
    CHECK(s_last_req.msg_type == RF_MSG_PLUGIN_CTRL && s_last_req.payload[0] == RF_PLUGIN_OP_LAUNCH &&
              strcmp((const char *)&s_last_req.payload[2], "snake") == 0 && (s_last_req.flags & RF_FLAG_ACK_REQ),
          "it names the operation and the id, and asks for an ACK");
    s_answer = -1;
    CHECK(rf_plugin_ctrl(1, RF_PLUGIN_OP_STOP, 0, NULL, &st) == -1, "no ACK: no answer");
    s_answer = 0;
    s_status = 0;
    CHECK(rf_plugin_ctrl(0, RF_PLUGIN_OP_STOP, 0, NULL, &st) == -1 && rf_plugin_ctrl(7, RF_PLUGIN_OP_STOP, 0, NULL, &st) == -1,
          "a slot out of range is refused");

    /* before any list: no room known */
    rf_plugin_space(1, &sp);
    CHECK(sp.data_free_kb == 0 && sp.tmp_free_kb == 0, "no room is known before a list");

    /* the list, with the room at its end */
    s_nreply = 0;
    entry(0, 3, RF_PLUGIN_TYPE_THEME | RF_PLUGIN_FLAG_ACTIVE, "neon", 1, 2, 3);
    entry(1, 3, RF_PLUGIN_TYPE_APP, "snake", 1, 0, 0);
    entry(1, 3, RF_PLUGIN_TYPE_APP, "snake", 1, 0, 0); /* the radio sent it twice */
    entry(2, 3, RF_PLUGIN_TYPE_APP, "Bad/Id", 1, 0, 0);
    end(3, 32028, 4096, 29356, 5120);
    int n = rf_plugin_list(1, e, RF_PLUGIN_LIST_MAX, 500);
    CHECK(n == 2, "the list holds each valid plugin once");
    CHECK(n >= 1 && strcmp(e[0].id, "neon") == 0 && e[0].type == RF_PLUGIN_TYPE_THEME &&
              (e[0].flags & RF_PLUGIN_FLAG_ACTIVE) && e[0].ver[0] == 1 && e[0].ver[1] == 2 && e[0].ver[2] == 3,
          "an entry: id, type, flags and version");
    CHECK(n >= 2 && strcmp(e[1].id, "snake") == 0 && e[1].type == RF_PLUGIN_TYPE_APP, "the app");
    rf_plugin_space(1, &sp);
    CHECK(sp.data_free_kb == 32028 && sp.data_keep_kb == 4096 && sp.tmp_free_kb == 29356 && sp.tmp_need_kb == 5120,
          "the room the remote reported is kept for the slot");
    rf_plugin_space(2, &sp);
    CHECK(sp.data_free_kb == 0, "another slot has none");

    /* an older remote: zeros at the end */
    s_nreply = 0;
    end(0, 0, 0, 0, 0);
    CHECK(rf_plugin_list(1, e, RF_PLUGIN_LIST_MAX, 500) == 0, "an empty list");
    rf_plugin_space(1, &sp);
    CHECK(sp.data_free_kb == 0 && sp.tmp_need_kb == 0, "a remote that reports no room: none known");

    /* no end: no list */
    s_nreply = 0;
    entry(0, 1, RF_PLUGIN_TYPE_APP, "snake", 1, 0, 0);
    CHECK(rf_plugin_list(1, e, RF_PLUGIN_LIST_MAX, 300) == -1, "a list without its end is no list");
    s_nreply = 0;
    s_answer = -1;
    CHECK(rf_plugin_list(1, e, RF_PLUGIN_LIST_MAX, 300) == -1, "no ACK: no list");
    s_answer = 0;

    /* a lost entry: the list is asked for again, and is never a short one */
    s_nreply = 0;
    entry(0, 3, RF_PLUGIN_TYPE_APP, "snake", 1, 0, 0);
    entry(1, 3, RF_PLUGIN_TYPE_THEME, "snake", 1, 0, 0);
    entry(2, 3, RF_PLUGIN_TYPE_APP, "doom", 1, 0, 0);
    end(3, 0, 0, 0, 0);
    CHECK(rf_plugin_list(1, e, RF_PLUGIN_LIST_MAX, 500) == 3, "an app and a theme of one name are two");
    s_lost_frame = 2;
    s_lost_lists = 1;
    CHECK(rf_plugin_list(1, e, RF_PLUGIN_LIST_MAX, 500) == 3, "a list with a lost entry is asked for again");
    s_lost_lists = 100;
    CHECK(rf_plugin_list(1, e, RF_PLUGIN_LIST_MAX, 500) == -1, "one that never comes whole is no list");
    CHECK(s_lost_lists == 97, "and is asked for three times");
    s_lost_lists = 0;

    /* frames outside a list request are not taken into one */
    {
        rf_frame_t f;
        uint8_t p[25] = { RF_PLUGIN_OP_ENTRY, 0, 1, RF_PLUGIN_TYPE_APP, 1, 0, 0, 'x' };
        rf_build_frame(&f, 1, RF_MSG_PLUGIN_CTRL, 0, 0, p, sizeof(p));
        rf_plugin_note_ctrl(1, &f);
        s_nreply = 0;
        end(0, 100, 10, 100, 10);
        CHECK(rf_plugin_list(1, e, RF_PLUGIN_LIST_MAX, 500) == 0, "an entry sent outside a request is dropped");
    }

    /* the app state the remote reports */
    {
        rf_frame_t f;
        uint8_t p[25] = { RF_PLUGIN_OP_APP_STATE, RF_APP_STATE_RUNNING, 'd', 'o', 'o', 'm' };
        rf_build_frame(&f, 2, RF_MSG_PLUGIN_CTRL, 9, RF_FLAG_ACK_REQ, p, sizeof(p));
        int sent = s_sent;
        rf_plugin_note_ctrl(2, &f);
        char id[RF_PLUGIN_ID_MAX + 1];
        CHECK(rf_plugin_app_state(2, id, sizeof(id)) == RF_APP_STATE_RUNNING && strcmp(id, "doom") == 0,
              "the running app is noted per slot");
        CHECK(s_sent == sent + 1, "a frame that asks for an ACK gets one");
    }

    /* the staged package paths hub_rf sends */
    mkdir(RF_PLUGIN_STAGE_DIR, 0700);
    const char *good = RF_PLUGIN_STAGE_DIR "/neon-1.0.0.tar.gz";
    FILE *f = fopen(good, "w");
    if (f) { fputs("x", f); fclose(f); }
    CHECK(rf_plugin_stage_path_ok(good), "a staged package");
    CHECK(!rf_plugin_stage_path_ok(RF_PLUGIN_STAGE_DIR "/missing-1.0.0.tar.gz"), "one that is not there");
    CHECK(!rf_plugin_stage_path_ok("/etc/passwd") && !rf_plugin_stage_path_ok(RF_PLUGIN_STAGE_DIR "/../x.tar.gz") &&
              !rf_plugin_stage_path_ok(RF_PLUGIN_STAGE_DIR "/a b.tar.gz") && !rf_plugin_stage_path_ok(RF_PLUGIN_STAGE_DIR "/x.zip"),
          "anything else is refused");
    unlink(good);
    CHECK(rf_plugin_install_start(6, good, "neon") == -2, "a remote without a screen takes no package");
    /* the remote takes one blob at a time: while an IR blob is sent (rf_blob.c), no package starts */
    f = fopen(good, "w");
    if (f) { fputs("x", f); fclose(f); }
    g_remote_versions[0].theme_api = 1;
    s_blob_busy = true;
    CHECK(rf_plugin_install_start(1, good, "neon") == -1 && !rf_plugin_busy(), "an IR blob being sent: busy, nothing starts");
    s_blob_busy = false;
    g_remote_versions[0].theme_api = 0;
    unlink(good);

    /* an app opened by a key */
    s_nreply = 0;
    entry(0, 3, RF_PLUGIN_TYPE_APP, "weather", 1, 0, 0);
    entry(1, 3, RF_PLUGIN_TYPE_APP, "roon", 1, 0, 0);
    entry(2, 3, RF_PLUGIN_TYPE_THEME, "neon", 1, 0, 0);
    end(3, 0, 0, 0, 0);
    s_app_remote = true;
    CHECK(!rf_plugin_open_app(1, "weather"), "a remote that runs no apps: nothing starts");
    g_remote_versions[0].plugin_api = 1;
    CHECK(!rf_plugin_open_app(0, "weather") && !rf_plugin_open_app(7, "weather") && !rf_plugin_open_app(1, "Bad/Id"),
          "a slot out of range or an invalid id is refused");
    CHECK(open_and_wait("weather", false, 0) && s_launches == 1 && s_stops == 0, "no app runs: one launch, nothing stopped");
    CHECK(strcmp((const char *)&s_last_req.payload[2], "weather") == 0 && s_last_req.payload[1] == RF_PLUGIN_ENTRY_APPS,
          "it names the app, opened as from the Apps screen");
    CHECK(open_and_wait("weather", true, 2) && s_stops == 1 && s_launches == 4 && !s_app_runs,
          "another app runs: it is stopped once, and the launch is sent again until it has ended");
    CHECK(open_and_wait("weather", true, 1000) && s_stops == 1 && s_launches > 5 && s_launches < 40,
          "an app that does not end: the launch is given up");
    s_answer = -1;
    CHECK(open_and_wait("weather", false, 0) && s_launches == 3 && s_stops == 0, "no answer: one request, on the air three times");
    s_answer = 0;
    CHECK(open_and_wait("doom", true, 0) && s_launches == 1 && s_stops == 0 && s_app_runs,
          "an app the remote does not have: the one that runs stays");
    CHECK(open_and_wait("neon", true, 0) && s_stops == 0 && s_app_runs, "nor for a theme of that name");
    s_lost_frame = 0; /* weather */
    s_lost_lists = 1;
    CHECK(open_and_wait("weather", true, 0) && s_stops == 1 && !s_app_runs, "the frame of the wanted app is lost once: it opens");
    app_remote(true, 0);
    s_lost_frame = 3; /* the end */
    s_lost_lists = 1;
    CHECK(rf_plugin_open_app(1, "weather"), "the end of the list is lost once");
    workers_done(30000);
    CHECK(s_stops == 1 && !s_app_runs, "it opens too");
    int listed = s_nreply;
    s_nreply = 0;
    app_remote(true, 0);
    CHECK(rf_plugin_open_app(1, "weather"), "a remote that does not say what it has");
    workers_done(30000);
    CHECK(s_launches == 1 && s_stops == 0 && s_app_runs, "keeps the app that runs");
    s_nreply = listed;
    s_lost_stops = 3; /* one request, on the air three times */
    CHECK(open_and_wait("weather", true, 0) && s_stops == 4 && !s_app_runs, "a stop the remote did not get is sent again");

    /* the last app asked for counts */
    app_remote(false, 0);
    s_hold = true;
    CHECK(rf_plugin_open_app(1, "roon"), "a key");
    CHECK(WAIT_UNTIL(s_on_air, 10000), "its first request goes out");
    CHECK(rf_plugin_open_app(1, "doom") && rf_plugin_open_app(1, "weather"), "and two more while its app opens");
    s_hold = false;
    workers_done(30000);
    CHECK(strcmp(s_asked, " roon weather") == 0 && s_launches == 2, "the first opens, then the last");
    app_remote(false, 0);
    s_hold = true;
    CHECK(rf_plugin_open_app(1, "roon"), "a key");
    CHECK(WAIT_UNTIL(s_on_air, 10000), "its first request goes out");
    CHECK(rf_plugin_open_app(1, "weather") && rf_plugin_open_app(1, "roon"), "another, and the first again");
    s_hold = false;
    workers_done(30000);
    CHECK(s_launches == 1 && strcmp(s_asked, " roon") == 0, "it opens, and nothing after it");
    app_remote(false, 0);
    CHECK(rf_plugin_open_app(1, "roon") && rf_plugin_open_app(1, "weather") && rf_plugin_open_app(1, "roon"), "the same without a pause");
    workers_done(30000);
    CHECK(s_launches >= 1 && strcmp(&s_asked[strlen(s_asked) - 5], " roon") == 0, "ends in the last one too");
    app_remote(true, 1000);
    CHECK(rf_plugin_open_app(1, "roon"), "an app that waits for another one to end");
    (void)WAIT_UNTIL(strstr(s_asked, " roon"), 10000);
    CHECK(rf_plugin_open_app(1, "weather"), "and a key for a third");
    (void)WAIT_UNTIL(strstr(s_asked, " weather"), 10000);
    CHECK(s_app_runs && strcmp(s_asked, " roon weather") == 0, "waits in its place");
    CHECK(rf_plugin_open_app(1, "doom"), "a key for an app the remote does not have");
    usleep(400 * 1000);
    CHECK(s_app_runs && strcmp(s_asked, " roon weather") == 0, "does not take that place");
    s_ends_after = 0;
    workers_done(30000);
    CHECK(!s_app_runs && strcmp(s_asked, " roon weather") == 0, "and opens once the other one has ended");
    CHECK(open_and_wait("roon", false, 0) && s_launches == 1, "and once it is done, a press opens an app again");

    /* two lists at once: each gets its own remote's */
    pthread_t th;
    s_hold_ms = 200;
    pthread_create(&th, NULL, list_slot_1, NULL);
    usleep(50 * 1000);
    n = rf_plugin_list(2, e, RF_PLUGIN_LIST_MAX, 10000);
    pthread_join(th, NULL);
    s_hold_ms = 0;
    CHECK(n == 2 && s_listed == 3, "a key and the web app ask for the lists of two remotes at once");

    /* a package on its way: the radio is its */
    f = fopen(good, "w");
    if (f) { fputs("x", f); fclose(f); }
    g_remote_versions[0].theme_api = 1;
    s_hold_ms = 500;
    app_remote(false, 0);
    CHECK(rf_plugin_install_start(1, good, "neon") == 0 && rf_plugin_busy() && !rf_plugin_open_app(1, "weather") && s_launches == 0,
          "a package transfer runs: nothing opens");
    for (int i = 0; i < 100 && rf_plugin_busy(); i++) usleep(50 * 1000);
    s_hold_ms = 0;
    g_remote_versions[0].theme_api = 0;
    unlink(good);
    s_app_remote = false;

    /* messages of an app to its Hub plugin: each has its own buffer, freed once it went on */
    for (int m = 1; m <= 3; m++) {
        rf_frame_t d;
        memset(&d, 0, sizeof(d));
        d.payload[0] = (uint8_t)m;
        d.payload[2] = 2;
        d.payload[3] = RF_PLUGIN_DATA_BYTES;
        memcpy(&d.payload[4], "weather\0hello, this i", RF_PLUGIN_DATA_BYTES);
        rf_plugin_note_data(1, &d);
        d.payload[1] = 1;
        d.payload[3] = 3;
        memcpy(&d.payload[4], "s ", 2);
        d.payload[6] = (uint8_t)('0' + m);
        rf_plugin_note_data(1, &d);
        rf_plugin_note_data(1, &d); /* resent: its message is done */
        char want[32];
        snprintf(want, sizeof(want), "\"hello, this is %d\"", m);
        CHECK(s_messages == m && strstr(s_message, want), "a message in two parts goes to the plugin once");
    }

    if (failed) {
        printf("[-] %d check(s) failed\n", failed);
        return 1;
    }
    printf("[+] rf_plugin: all passed\n");
    return 0;
}
