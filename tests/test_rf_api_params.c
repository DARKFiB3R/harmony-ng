/* hub_rf's local RF API took its parameters by substring search over the whole request and
 * matched routes by prefix: a slot that was not "slot=1" or "slot=2" in the query (slot=3, a JSON
 * body, a typing error) meant "every remote" for unpair, "GET /api/rf/pairing-state" started
 * pairing, and the POST /api/rf/stop-pair both web UIs send got the status object. Runs the real
 * hub_rf sources (main renamed) with the RF API on a test port and /dev/rfspi a socket pair.
 * Also POST /api/rf/picture: one at a time, no slot without a screen, not beside a config push, and
 * the keys of its source set only by a request that was taken.
 * Also the raw frame route, GET /api/rf/send (docs/API.md 7.3): the bytes the radio gets. */
#undef main
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "rf_state.h"
#include "rf_spi.h"
#include "rf_api.h"
#include "rf_blob.h"
#include "rf_pairing.h"
#include "rf_ota.h"
#include "rf_radio_fw.h"
#include "wait_until.h"

static int s_failures;
#define CHECK(cond, ...) do { if (!(cond)) { printf("  [FAIL] " __VA_ARGS__); printf("\n"); s_failures++; } } while (0)

/* The status of the answer; its body goes to body (when given) */
static int api_body(const char *req, char *body, size_t body_len) {
    if (body && body_len) body[0] = '\0';
    int s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in sin = { .sin_family = AF_INET, .sin_port = htons(RF_API_PORT) };
    sin.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    for (int i = 0; i < 50 && connect(s, (struct sockaddr *)&sin, sizeof(sin)) != 0; i++) {
        close(s);
        usleep(50000);
        s = socket(AF_INET, SOCK_STREAM, 0);
    }
    if (write(s, req, strlen(req)) < 0) { close(s); return -1; }
    static char resp[32768];
    ssize_t n = 0, r;
    while (n < (ssize_t)sizeof(resp) - 1 && (r = read(s, resp + n, sizeof(resp) - 1 - (size_t)n)) > 0) n += r;
    close(s);
    if (n < 12) return -1;
    resp[n] = '\0';
    const char *b = strstr(resp, "\r\n\r\n");
    if (body && body_len && b) snprintf(body, body_len, "%s", b + 4);
    return atoi(resp + 9);
}

static int api(const char *req) { return api_body(req, NULL, 0); }

static void pair_both(void) {
    for (int i = 0; i < MAX_PAIRED_REMOTES; i++) {
        g_paired_remotes[i].slot = (uint8_t)(i + 1);
        g_paired_remotes[i].active = true;
        g_paired_remotes[i].rf_addr[0] = (uint8_t)(0x10 + i);
    }
    g_has_paired_device = true;
}

#define X8(s) s s s s s s s s
#define HEX64 X8("0123456789abcdef")

/* What the radio got since the last call, in hex; empty for nothing, not even a write of no bytes */
static const char *radio_hex(int radio) {
    static char hex[2 * 256 + 1];
    uint8_t raw[256];
    size_t len = 0;
    ssize_t n;
    while (len < sizeof(raw) && (n = recv(radio, raw + len, sizeof(raw) - len, MSG_DONTWAIT)) > 0) len += (size_t)n;
    if (n == 0) return "an empty write";
    hex[0] = '\0';
    for (size_t i = 0; i < len; i++) snprintf(hex + 2 * i, 3, "%02x", raw[i]);
    return hex;
}

static void test_raw_frame(int radio) {
    static const char SENT[] = "{\"status\":\"sent\"}";
    static const char BUSY[] = "{\"error\":\"RF OTA in progress\",\"ok\":false}";
    static const char STATUS[] = "\"slots\":["; /* the status object of 7.1 */
    static const char ASK_ADDRESS[] = "10ff83b5030000"; /* the status asks the radio for its address */
    static const struct { const char *request; bool ota; int status; const char *body, *radio; } cases[] = {
        { "GET /api/rf/send?hex=120150000000000000000000000000000000000000000000000000000000", false, 200, SENT,
          "120150000000000000000000000000000000000000000000000000000000" },
        { "GET /api/rf/send?hex=aAfF09", false, 200, SENT, "aaff09" },
        { "GET /api/rf/send?hex=" HEX64, false, 200, SENT, HEX64 },
        { "GET /api/rf/send?hex=" HEX64 "77", false, 200, SENT, HEX64 }, /* 64 bytes at most */
        { "GET /api/rf/send?hex=1234zz56", false, 200, SENT, "1234" },
        { "GET /api/rf/send?hex=121g56", false, 200, SENT, "12" }, /* one digit is not a pair */
        { "GET /api/rf/send?hex=12-156", false, 200, SENT, "12" },
        { "GET /api/rf/send?hex=+1", false, 200, SENT, "" },
        { "GET /api/rf/send?hex=123", false, 200, SENT, "12" },
        { "GET /api/rf/send?hex=12&slot=1", false, 200, SENT, "12" },
        { "GET /api/rf/send?hex=", false, 200, SENT, "" },
        { "GET /api/rf/send?hex=zz12", false, 200, SENT, "" },
        { "GET /api/rf/send", false, 200, STATUS, ASK_ADDRESS },
        { "GET /api/rf/send?slot=1&hex=12", false, 200, STATUS, ASK_ADDRESS },
        { "POST /api/rf/send?hex=12", false, 200, STATUS, ASK_ADDRESS },
        { "GET /api/rf/send?hex=12", true, 409, BUSY, "" },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        static char body[32768];
        char req[512];
        snprintf(req, sizeof(req), "%s HTTP/1.1\r\nHost: x\r\n\r\n", cases[i].request);
        g_rf_ota.in_progress = cases[i].ota;
        int st = api_body(req, body, sizeof(body));
        g_rf_ota.in_progress = false;
        const char *got = radio_hex(radio);
        bool body_ok = cases[i].body == STATUS ? strstr(body, STATUS) != NULL : !strcmp(body, cases[i].body);
        CHECK(st == cases[i].status && body_ok && !strcmp(got, cases[i].radio),
              "%s%s answered %d with %.80s, the radio got \"%s\"", cases[i].request, cases[i].ota ? " (RF OTA)" : "",
              st, body, got);
    }
}

/* The remote of the pictures: it answers a START once s_pic_answer is set, with s_pic_status. The Hub
 * waits for that answer as long as it takes: a slow machine sends no START twice */
static volatile int s_pic_on, s_pic_starts, s_pic_stop, s_pic_answer;
int __real_rf_send_frame_acked(rf_frame_t *f, int timeout_ms);
int __wrap_rf_send_frame_acked(rf_frame_t *f, int timeout_ms) {
    return __real_rf_send_frame_acked(f, s_pic_on ? 20000 : timeout_ms);
}
static volatile uint8_t s_pic_status;
static void *picture_remote(void *arg) {
    uint8_t b[64];
    while (!s_pic_stop) {
        ssize_t n = recv(*(int *)arg, b, sizeof(b), MSG_DONTWAIT);
        if (n <= 0) { usleep(2000); continue; }
        if (n < 30 || b[0] != 0x12 || !(b[4] & RF_FLAG_ACK_REQ)) continue;
        if (b[3] == RF_MSG_BLOB_START) { s_pic_starts++; (void)WAIT_UNTIL(s_pic_answer, 10000); }
        uint8_t p[25] = {0};
        p[1] = s_pic_status;
        rf_signal_ack_from(1, b[2] & 0x0F, s_pic_status, p);
    }
    return NULL;
}

static char s_first_body[256];
static volatile int s_first_status;
static void *first_picture(void *arg) {
    s_first_status = api_body(arg, s_first_body, sizeof(s_first_body));
    return NULL;
}

#define PICTURE(q) "POST /api/rf/picture" q " HTTP/1.1\r\nHost: x\r\nContent-Length: 0\r\n\r\n"
static void test_picture(int radio) {
    char body[256], req[700], names[420], sock[64];
    pthread_t rem, first;
    pair_both();
    snprintf(sock, sizeof(sock), "/tmp/pic_api_%d.sock", (int)getpid());
    extern const char *g_rf_picture_keys_sock;
    g_rf_picture_keys_sock = sock;
    struct sockaddr_un sun = { .sun_family = AF_UNIX };
    snprintf(sun.sun_path, sizeof(sun.sun_path), "%s", sock);
    int src = socket(AF_UNIX, SOCK_DGRAM, 0);
    CHECK(bind(src, (struct sockaddr *)&sun, sizeof(sun)) == 0, "bind");
    FILE *f = fopen("/tmp/rf_picture.jpg", "w");
    CHECK(f != NULL, "the picture's file");
    if (!f) return;
    fputs("a picture", f);
    fclose(f);
    s_pic_status = RF_BLOB_CLOSED;
    s_pic_on = 1;
    pthread_create(&rem, NULL, picture_remote, &radio);

    g_paired_remotes[1].active = false;
    int st = api_body(PICTURE("?slot=2"), body, sizeof(body));
    CHECK(st == 400 && !s_pic_starts, "a slot without a remote: %d, %d START", st, s_pic_starts);
    g_paired_remotes[1].active = true;
    memset(names, 'A', sizeof(names));
    names[RF_PICTURE_KEYS_MAX] = 0;
    snprintf(req, sizeof(req), PICTURE("?slot=1&keys=%s"), names);
    st = api_body(req, body, sizeof(body));
    CHECK(st == 400 && !s_pic_starts, "keys too long: %d, %d START", st, s_pic_starts);
    g_config_push_running = 1;
    st = api_body(PICTURE("?slot=1&keys=Mute"), body, sizeof(body));
    CHECK(st == 409 && strstr(body, "config push") && !s_pic_starts, "during a config push: %d %s", st, body);
    g_config_push_running = 0;
    CHECK(rf_picture_key(1, "Mute", "press") == 0, "a refused request set its keys");

    pthread_create(&first, NULL, first_picture, PICTURE("?slot=1&keys=Select"));
    (void)WAIT_UNTIL(s_pic_starts, 10000);
    st = api_body(PICTURE("?slot=1"), body, sizeof(body));
    CHECK(st == 409 && strstr(body, "busy") && strstr(body, "\"closed\":false"), "a second one meanwhile: %d %s", st, body);
    CHECK(rf_picture_key(1, "Select", "press") == 1 && rf_picture_key(1, "Select", "release") == 1,
          "the refused one took the keys of the first");
    s_pic_answer = 1;
    pthread_join(first, NULL);
    CHECK(s_pic_starts == 1 && s_first_status == 409 && strstr(s_first_body, "\"closed\":true"),
          "closed by the user: %d %s, %d START", s_first_status, s_first_body, s_pic_starts);
    CHECK(rf_picture_key(1, "Select", "press") == 0, "closed: the key goes to the activity again");

    unlink("/tmp/rf_picture.jpg");
    st = api_body(PICTURE("?slot=1&keys=Select"), body, sizeof(body));
    CHECK(st == 409 && strstr(body, "no picture") && s_pic_starts == 1, "no file: %d %s", st, body);
    CHECK(rf_picture_key(1, "Select", "press") == 0, "no file: keys set");
    s_pic_on = 0;
    s_pic_stop = 1;
    pthread_join(rem, NULL);
    close(src);
    unlink(sock);
}

int main(void) {
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sv) != 0) return 1;
    g_rf_fd = sv[0];
    pair_both();
    pthread_t th;
    pthread_create(&th, NULL, api_server_worker, NULL);

    test_raw_frame(sv[1]);
    test_picture(sv[1]);

    CHECK(api("POST /api/rf/diag-start?slot=2 HTTP/1.1\r\n\r\n") == 409, "unsupported handset");
    g_remote_versions[1].caps13 = 0x8F; /* restored without a new report */
    CHECK(api("POST /api/rf/diag-start?slot=2&source=other HTTP/1.1\r\n\r\n") == 400, "unknown source");
    CHECK(api("POST /api/rf/diag-start?slot=2&kb=65 HTTP/1.1\r\n\r\n") == 400, "oversized tail");
    CHECK(api("POST /api/rf/diag-start?slot=2 HTTP/1.1\r\n\r\n") == 202, "diagnostic defaults");
    CHECK(api("GET /api/rf/diag-status?slot=2 HTTP/1.1\r\n\r\n") == 200, "diagnostic status");
    CHECK(api("GET /api/rf/diag-download?slot=2 HTTP/1.1\r\n\r\n") == 409, "unfinished capture");
    CHECK(api("POST /api/rf/diag-cancel?slot=2 HTTP/1.1\r\n\r\n") == 200, "cancel diagnostics");
    rf_diag_forget(2);

    char language_body[4096];
    int language_status = api_body(
        "POST /api/rf/remote-config?slot=1 HTTP/1.1\r\nHost: x\r\nContent-Length: 17\r\n\r\n{\"language\":\"he\"}",
        language_body, sizeof(language_body));
    CHECK(language_status == 200, "Hebrew settings POST returned %d", language_status);
    language_status = api_body("GET /api/rf/remote-config?slot=1 HTTP/1.1\r\nHost: x\r\n\r\n", language_body, sizeof(language_body));
    cJSON *language_json = cJSON_Parse(language_body);
    cJSON *language_value = cJSON_GetObjectItem(language_json, "language");
    CHECK(language_status == 200 && cJSON_IsString(language_value) && !strcmp(language_value->valuestring, "he"),
          "Hebrew API round trip returned %s", language_body);
    cJSON_Delete(language_json);

    int st = api("POST /api/rf/unpair?slot=7 HTTP/1.1\r\nHost: x\r\n\r\n");
    CHECK(st == 400 && g_paired_remotes[0].active && g_paired_remotes[1].active,
          "unpair?slot=7 answered %d, slot 1 %s, slot 2 %s", st,
          g_paired_remotes[0].active ? "paired" : "unpaired", g_paired_remotes[1].active ? "paired" : "unpaired");

    pair_both();
    st = api("POST /api/rf/unpair HTTP/1.1\r\nHost: x\r\nContent-Type: application/json\r\nContent-Length: 10\r\n\r\n{\"slot\":2}");
    CHECK(st == 200 && g_paired_remotes[0].active && !g_paired_remotes[1].active,
          "unpair with {\"slot\":2} answered %d, slot 1 %s, slot 2 %s", st,
          g_paired_remotes[0].active ? "paired" : "unpaired", g_paired_remotes[1].active ? "paired" : "unpaired");

    pair_both();
    st = api("POST /api/rf/unpair?slot=1 HTTP/1.1\r\nHost: x\r\n\r\n");
    CHECK(st == 200 && !g_paired_remotes[0].active && g_paired_remotes[1].active, "control: unpair?slot=1 (%d)", st);

    pair_both();
    st = api("GET /api/rf/pairing-state HTTP/1.1\r\nHost: x\r\n\r\n");
    CHECK(!g_pairing_mode, "GET /api/rf/pairing-state started pairing (%d)", st);
    stop_pairing_mode();

    st = api("POST /api/rf/pair HTTP/1.1\r\nHost: x\r\n\r\n");
    CHECK(st == 200 && g_pairing_mode, "control: POST /api/rf/pair (%d)", st);
    st = api("POST /api/rf/stop-pair HTTP/1.1\r\nHost: x\r\n\r\n");
    CHECK(!g_pairing_mode, "POST /api/rf/stop-pair (the web UIs' call) left pairing on (%d)", st);
    stop_pairing_mode();

    st = api("POST /api/rf/wake?slot=x HTTP/1.1\r\nHost: x\r\n\r\n");
    CHECK(st == 400, "wake?slot=x answered %d", st);

    st = api("POST /api/rf/push-icon?type=activity HTTP/1.1\r\nHost: x\r\nX-Note: id=abc\r\n\r\n");
    CHECK(st == 400, "push-icon took its id from a header (%d)", st);

    /* the key layer route answers a bad slot itself, with the layers' state and ok false (API.md) */
    static const char *const bad_layer[] = { "slot=7&on=1", "slot=0&on=1", "slot=all&on=1", "slot=x&on=0" };
    for (size_t i = 0; i < sizeof(bad_layer) / sizeof(bad_layer[0]); i++) {
        char req[160], body[2048];
        snprintf(req, sizeof(req), "POST /api/rf/layer?%s HTTP/1.1\r\nHost: x\r\n\r\n", bad_layer[i]);
        st = api_body(req, body, sizeof(body));
        CHECK(st == 400 && strstr(body, "\"ok\":false") && strstr(body, "\"slots\":["),
              "layer?%s answered %d with %s", bad_layer[i], st, body);
    }
    {
        char body[2048];
        st = api_body("GET /api/rf/layer?slot=7 HTTP/1.1\r\nHost: x\r\n\r\n", body, sizeof(body));
        CHECK(st == 200 && strstr(body, "\"ok\":true") && strstr(body, "\"slots\":["),
              "GET layer (it takes no slot) answered %d with %s", st, body);
    }
    /* the layer route takes all its parameters from a JSON body too, as the other rf routes do */
    st = api("POST /api/rf/layer HTTP/1.1\r\nHost: x\r\nContent-Length: 17\r\n\r\n{\"slot\":1,\"on\":0}");
    CHECK(st == 200, "layer with slot and on in a JSON body answered %d", st);
    st = api("POST /api/rf/layer HTTP/1.1\r\nHost: x\r\nContent-Length: 21\r\n\r\n{\"slot\":1,\"on\":false}");
    CHECK(st == 200, "layer with on false in a JSON body answered %d", st);
    st = api("POST /api/rf/layer HTTP/1.1\r\nHost: x\r\nContent-Length: 17\r\n\r\n{\"slot\":1,\"on\":5}");
    CHECK(st == 400, "layer with on 5 in a JSON body answered %d", st);

    /* an RF update for a remote older than 2.4.0 (its installer wants elite_ui): 409 needs_usb,
       no worker started; 2.4.0 is not refused by that check */
    {
        char body[1024];
        snprintf(g_remote_versions[0].sw_version, sizeof(g_remote_versions[0].sw_version), "%s", "2.3.0");
        g_remote_versions[0].ota_sent[0] = '\0';
        int code_before = g_rf_ota.status_code;
        st = api_body("POST /api/rf/ota-start?slot=1 HTTP/1.1\r\nHost: x\r\n\r\n", body, sizeof(body));
        CHECK(st == 409 && strstr(body, "\"needs_usb\"") && strstr(body, "deploy_remote.py") &&
              g_rf_ota.status_code == code_before && !g_rf_ota.in_progress,
              "ota-start for a 2.3.0 remote answered %d with %s (update status %d)", st, body, g_rf_ota.status_code);
        /* /api/rf/status names it per slot: true for 2.3.0, false for 2.4.0 and while unknown */
        static const struct { const char *ver; const char *want; } st_cases[] = {
            { "2.3.0", "\"needs_usb\":true" }, { "2.4.0", "\"needs_usb\":false" }, { "unknown", "\"needs_usb\":false" } };
        for (size_t i = 0; i < sizeof(st_cases) / sizeof(st_cases[0]); i++) {
            static char sbody[32768];
            snprintf(g_remote_versions[0].sw_version, sizeof(g_remote_versions[0].sw_version), "%s", st_cases[i].ver);
            st = api_body("GET /api/rf/status HTTP/1.1\r\nHost: x\r\n\r\n", sbody, sizeof(sbody));
            const char *s1 = strstr(sbody, "{\"slot\":1,");
            const char *s2 = s1 ? strstr(s1 + 1, "{\"slot\":") : NULL;
            const char *f = s1 ? strstr(s1, st_cases[i].want) : NULL;
            CHECK(st == 200 && f && (!s2 || f < s2), "status of a %s remote: %s missing in slot 1 (%d)",
                  st_cases[i].ver, st_cases[i].want, st);
        }
        snprintf(g_remote_versions[0].sw_version, sizeof(g_remote_versions[0].sw_version), "%s", "unknown");
    }

    /* restart after a restored slot table: asked for, then only once nothing runs */
    CHECK(!rf_restart_due(), "a restart was due before one was asked for");
    st = api("POST /api/rf/restart HTTP/1.1\r\nHost: x\r\nContent-Length: 2\r\n\r\n{}");
    CHECK(st == 202 && g_restart_requested, "POST /api/rf/restart answered %d", st);
    g_pairing_mode = true;
    CHECK(!rf_restart_due(), "a restart cut a pairing window short");
    g_pairing_mode = false;
    g_config_push_running = true;
    CHECK(!rf_restart_due(), "a restart cut a config push short");
    g_config_push_running = false;
    g_rf_ota.status_code = 3;
    CHECK(!rf_restart_due(), "a restart cut an update in preparation short");
    g_rf_ota.status_code = 0;
    CHECK(rf_restart_due(), "no restart once idle");
    g_restart_requested = false;
    /* The radio's firmware: only with a boolean, and not on a system without the programmer */
    st = api("POST /api/rf/radio-firmware HTTP/1.1\r\nHost: x\r\nContent-Length: 2\r\n\r\n{}");
    CHECK(st == 400, "radio-firmware without \"fast\" answered %d", st);
    st = api("POST /api/rf/radio-firmware HTTP/1.1\r\nHost: x\r\nContent-Length: 13\r\n\r\n{\"fast\":true}");
    CHECK(st == 409 && !g_restart_requested, "radio-firmware without the programmer answered %d", st);
    /* with it (-DCC2544_PROG_KO): the wish for the next start, never during an RF or Hub update */
    FILE *ko = fopen("/data/harmony_cc2544_prog.ko", "w");
    if (ko) fclose(ko);
    unlink(RF_RADIO_FW_WISH);
    pthread_mutex_lock(&g_ota_lock);
    g_rf_ota.in_progress = true;
    pthread_mutex_unlock(&g_ota_lock);
    st = api("POST /api/rf/radio-firmware HTTP/1.1\r\nHost: x\r\nContent-Length: 13\r\n\r\n{\"fast\":true}");
    CHECK(st == 409 && !g_restart_requested && access(RF_RADIO_FW_WISH, F_OK) != 0,
          "radio-firmware during an RF update answered %d", st);
    pthread_mutex_lock(&g_ota_lock);
    g_rf_ota.in_progress = false;
    pthread_mutex_unlock(&g_ota_lock);
    FILE *flag = fopen("/tmp/hub_updating.flag", "w");
    if (flag) fclose(flag);
    st = api("POST /api/rf/radio-firmware HTTP/1.1\r\nHost: x\r\nContent-Length: 13\r\n\r\n{\"fast\":true}");
    CHECK(st == 409 && !g_restart_requested && access(RF_RADIO_FW_WISH, F_OK) != 0,
          "radio-firmware during a Hub update answered %d", st);
    unlink("/tmp/hub_updating.flag");
    static const char *const wishes[][2] = { { "{\"fast\":true}", "1" }, { "{\"fast\":false}", "0" } };
    for (int i = 0; i < 2; i++) {
        char req[160], got[4] = "";
        snprintf(req, sizeof(req), "POST /api/rf/radio-firmware HTTP/1.1\r\nHost: x\r\nContent-Length: %zu\r\n\r\n%s",
                 strlen(wishes[i][0]), wishes[i][0]);
        st = api(req);
        FILE *w = fopen(RF_RADIO_FW_WISH, "r");
        if (w) {
            if (!fgets(got, sizeof(got), w)) got[0] = '\0';
            fclose(w);
        }
        CHECK(st == 202 && g_restart_requested && !strcmp(got, wishes[i][1]),
              "radio-firmware %s answered %d and left \"%s\"", wishes[i][0], st, got);
        g_restart_requested = false;
        unlink(RF_RADIO_FW_WISH);
    }
    unlink("/data/harmony_cc2544_prog.ko");

    if (s_failures) {
        printf("[-] test_rf_api_params: %d failure(s)\n", s_failures);
        return 1;
    }
    printf("[+] test_rf_api_params: routes match exactly, the slot comes from the query or the JSON body, a raw frame is sent as given\n");
    return 0;
}
