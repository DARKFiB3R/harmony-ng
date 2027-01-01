/* Home Assistant devices on the remote (docs/HARMONY_RF_PROTOCOL.md 5.3), on the real hub_rf
 * sources: config_push_worker() with /dev/rfspi a socket pair and a radio thread that ACKs every
 * frame, as test_rf_push_ui_opts.c.
 * - Slot 1 reports RF_CAP_HA_DEVICES, slot 2 does not. devices.json holds a plain device, a
 *   HomeAssistant device, one no longer exported and another plain device: slot 1 gets the plain
 *   ones first and the HomeAssistant one after them, slot 2 only the plain ones, at the same
 *   indexes, and no RF_MSG_HA_* frame.
 * - RF_MSG_HA_DEVICE: the kinds as nibbles, the state fields as 3 bits, one frame per 24 commands,
 *   one with none for an empty page, 0xF for a command that is not exported; RF_MSG_DEVICE_CMD_CHUNK carries the command's label;
 *   RF_MSG_HA_TEXT the group, the area (UTF-8), a label over 22 bytes and the select's options,
 *   20 bytes a frame; CONFIG_END's count takes them in; RF_MSG_HA_BRIDGE follows the push.
 * - At most 255 RF_MSG_HA_TEXT frames: the long labels go first, then the areas, then the options
 *   of whole selects from the last one back.
 * - The page a remote holds: its checksum, kept over a restart; a page that changed since the push
 *   refuses the values and has no input index.
 * - RF_MSG_HA_VALUE (rf_ha_value()): a slider in thousandths becomes 0..1, a select's index its
 *   option; the ACK statuses for a wrong kind, a value out of range, an unknown device and the
 *   bridge away; an entry of the device's screen_buttons, one with a fixed value. enqueue_remote_device_cmd_slot() is
 *   wrapped (-Wl,--wrap) to see what goes to hub_daemon.
 * - A thermostat: its target only to a remote with RF_CAP9_HA_CLIMATE, with its range as text; the
 *   fields of its mode and fan speed, and their indexes and the room's temperature in the state.
 * - A plugin device with sliders or selects: its page at its own place, only to a remote with
 *   RF_CAP_PLUGIN_CONTROLS; not one byte differs for the others.
 * - RF_MSG_HA_STATE: which devices, to whom and when; a newer state in place of one not ACKed yet;
 *   nothing before all is read, during a remote update or while a push must follow. */
#undef main
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <sys/socket.h>

#include "rf_state.h"
#include "rf_spi.h"
#include "rf_keymap.h"
#include "rf_config_push.h"
#include "rf_ha.h"
#include "rf_ha_page.h"
#include "rf_api.h"
#include "workers.h"

#define MAX_FRAMES 4096

typedef struct {
    uint8_t type, seq;
    uint8_t p[25];
    int at; /* its place among all slots' frames */
} frame_t;

static int s_radio_fd = -1;
static volatile int s_stop;
static volatile int s_asleep; /* the remotes ACK nothing */
static volatile int s_asleep_slot; /* this one ACKs nothing */
static frame_t s_frames[3][MAX_FRAMES];
static int s_frame_count[3];

static volatile int s_restart_before_ack; /* slot 1's remote_ui starts again before it ACKs the next state */

static void *radio_worker(void *arg) {
    (void)arg;
    uint8_t buf[64];
    while (!s_stop) {
        ssize_t n = recv(s_radio_fd, buf, sizeof(buf), MSG_PEEK); /* taken below: settle() */
        if (n <= 0) break;
        if (n >= 30 && buf[0] == 0x12) {
            int slot = buf[1] & 0x0F;
            if (slot >= 1 && slot <= 2 && s_frame_count[slot] < MAX_FRAMES) {
                frame_t *fr = &s_frames[slot][s_frame_count[slot]++];
                fr->type = buf[3];
                fr->seq = buf[2] & 0x0F;
                memcpy(fr->p, &buf[5], 25);
                static int at;
                fr->at = ++at;
            }
            if (s_restart_before_ack && slot == 1 && buf[3] == RF_MSG_HA_STATE) {
                s_restart_before_ack = 0;
                rf_ha_slot_started(1, 1);
            }
            if (!s_asleep && slot != s_asleep_slot) rf_signal_ack(buf[2] & 0x0F, 0, NULL);
        }
        recv(s_radio_fd, buf, sizeof(buf), 0);
    }
    return NULL;
}

/* An awake remote's ACK is waited for as long as it takes, so a slow machine sends no frame twice.
 * s_hold_retry: a send without an ACK returns only once the test has made its next change. */
static volatile int s_hold_retry;
int __real_rf_send_frame_acked(rf_frame_t *f, int timeout_ms);
int __wrap_rf_send_frame_acked(rf_frame_t *f, int timeout_ms) {
    bool sleeps = s_asleep || f->dev_slot == s_asleep_slot;
    int r = __real_rf_send_frame_acked(f, sleeps ? timeout_ms : 20000);
    if (r != 0) (void)WAIT_UNTIL(!s_hold_retry, 20000);
    return r;
}

/* Waits until no sender thread runs and the remotes have taken every frame: rf_ha.c sends nothing
 * more on its own from here on, so a frame too many is there now */
static void settle(void) {
    int unread = 0;
    if (!WAIT_UNTIL(__atomic_load_n(&s_workers, __ATOMIC_SEQ_CST) == 0 && /* rf_ha.c's senders */
                    (g_rf_fd < 0 || (ioctl(s_radio_fd, FIONREAD, &unread) == 0 && unread == 0)), 30000)) {
        printf("[-] a sender thread still runs after 30 s\n");
        exit(1);
    }
}

/* what rf_ha_value() hands to hub_daemon */
static int s_cmds;
static char s_dev[64], s_cmd[64], s_cmd_id[64], s_value[RF_VALUE_MAX];
static char s_tr[16], s_plug[64];
/* a remote plugin's transfer (rf_plugin.c) */
static volatile int s_plugin_transfer;
bool __wrap_rf_plugin_busy(void) { return s_plugin_transfer; }
/* another blob on its way to a remote, the IR tables (rf_blob.c) */
static volatile int s_blob_transfer;
bool __wrap_rf_blob_busy(void) { return s_blob_transfer; }

void __wrap_enqueue_remote_device_cmd_slot(uint8_t slot, const char *dev_id, const char *cmd, const char *cmd_id,
                                           const char *tr, const char *plug, const char *value) {
    (void)slot;
    s_cmds++;
    snprintf(s_tr, sizeof(s_tr), "%s", tr ? tr : "");
    snprintf(s_plug, sizeof(s_plug), "%s", plug ? plug : "");
    snprintf(s_dev, sizeof(s_dev), "%s", dev_id ? dev_id : "");
    snprintf(s_cmd, sizeof(s_cmd), "%s", cmd ? cmd : "");
    snprintf(s_cmd_id, sizeof(s_cmd_id), "%s", cmd_id ? cmd_id : "");
    snprintf(s_value, sizeof(s_value), "%s", value ? value : "");
}

/* hub_daemon's GET /api/ha-bridge, for rf_ha.c reading a state it does not know: s_daemon_bridge
   1 or 0 is its "connected", -1 no answer. The real one gives the body alone. Any other request gets no answer (no hub_daemon). */
static volatile int s_daemon_bridge = -1;
static volatile int s_bridge_reads;
#define NO_STATES "{\"ok\":true,\"devices\":[]}"
static const char *volatile s_daemon_states = NO_STATES; /* GET /api/device-state's body, NULL: fails */
static volatile int s_state_reads;
int __wrap_http_request_local(int port, const char *method, const char *endpoint, const char *json_body,
                              char *resp, size_t resp_len, int timeout_ms) {
    (void)port; (void)json_body; (void)timeout_ms;
    if (resp && resp_len) resp[0] = '\0';
    if (strcmp(method, "GET") == 0 && strcmp(endpoint, "/api/device-state") == 0) {
        s_state_reads++;
        if (!s_daemon_states) return -1;
        if (resp) snprintf(resp, resp_len, "%s", s_daemon_states);
        return 200;
    }
    if (strcmp(method, "GET") != 0 || strcmp(endpoint, "/api/ha-bridge") != 0) return -1;
    s_bridge_reads++;
    if (s_daemon_bridge < 0) return -1;
    if (resp) snprintf(resp, resp_len, "{\"connected\":%s}", s_daemon_bridge ? "true" : "false");
    return 200;
}

static void write_file(const char *path, const char *text);

/* the custom images on their way to the remotes: how many tries, and what each gives */
static volatile int s_icon_syncs, s_icon_result;
static volatile int s_group_icons[3]; /* those of device groups ("mygroup"), by slot */
static volatile int s_update_begins; /* a remote update takes the radio during the next one */
int __wrap_custom_icon_registry_sync_remote(uint8_t slot, uint16_t id, const char *name) {
    (void)id;
    if (slot < 3 && strncmp(name, "mygroup", 7) == 0) s_group_icons[slot]++;
    s_icon_syncs++;
    if (s_update_begins) g_rf_ota.status_code = 3;
    s_update_begins = 0;
    return s_icon_result;
}

/* s_choose_again: another icon is chosen while rf_ha.c reads the file of the one before */
static volatile int s_choose_again;
bool __real_custom_icon_registry_has_uploaded_file(const char *name);
bool __wrap_custom_icon_registry_has_uploaded_file(const char *name) {
    if (s_choose_again) {
        s_choose_again = 0;
        write_file("/data/harmony/config/ha_icons.json", "{}");
        rf_ha_icons_changed();
    }
    return __real_custom_icon_registry_has_uploaded_file(name);
}

static void write_file(const char *path, const char *text) {
    FILE *f = fopen(path, "w");
    if (!f) { perror(path); exit(1); }
    fputs(text, f);
    fclose(f);
}

static void run_push(void) {
    settle(); /* a sender started before this push has nothing in it */
    memset(s_frame_count, 0, sizeof(s_frame_count));
    s_stop = 0;
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sv) != 0) { perror("socketpair"); exit(1); }
    g_rf_fd = sv[0];
    s_radio_fd = sv[1];
    pthread_t th;
    test_thread(&th, NULL, radio_worker, NULL);
    rf_keymap_invalidate_devices_cache();
    rf_keymap_invalidate_activities_cache();
    rf_keymap_invalidate_map(1);
    rf_keymap_invalidate_map(2);
    config_push_worker(NULL);
    s_stop = 1;
    shutdown(sv[0], SHUT_RDWR);
    pthread_join(th, NULL);
    close(sv[0]);
    close(sv[1]);
    g_rf_fd = -1; /* a later send fails instead of writing to a reused descriptor */
}

static int count_type(int slot, uint8_t type) {
    int n = 0;
    for (int i = 0; i < s_frame_count[slot]; i++) n += s_frames[slot][i].type == type;
    return n;
}

static const frame_t *nth_type(int slot, uint8_t type, int nth) {
    for (int i = 0; i < s_frame_count[slot]; i++) {
        if (s_frames[slot][i].type == type && nth-- == 0) return &s_frames[slot][i];
    }
    return NULL;
}

/* RF_MSG_HA_TEXT frames of slot for (what, dev, cmd, opt), joined in offset order into out */
static int ha_text(int slot, int what, int dev, int cmd, int opt, char *out, size_t out_sz) {
    int frames = 0;
    size_t len = 0;
    out[0] = '\0';
    for (int i = 0; i < s_frame_count[slot]; i++) {
        const frame_t *fr = &s_frames[slot][i];
        if (fr->type != RF_MSG_HA_TEXT || fr->p[0] != what || fr->p[1] != dev || fr->p[2] != cmd || fr->p[3] != opt)
            continue;
        if (fr->p[4] != len) return -1; /* out of order or a gap */
        size_t part = strnlen((const char *)&fr->p[5], RF_HA_TEXT_PART);
        if (len + part >= out_sz) return -1;
        memcpy(out + len, &fr->p[5], part);
        len += part;
        out[len] = '\0';
        frames++;
    }
    return frames;
}

static int count_text(int slot, int what) {
    int n = 0;
    for (int i = 0; i < s_frame_count[slot]; i++)
        n += s_frames[slot][i].type == RF_MSG_HA_TEXT && s_frames[slot][i].p[0] == what;
    return n;
}

/* RF_MSG_HA_DEVICE payload[16..23]: the fields of the first 21 commands, 3 bits each */
static unsigned long long fields_of(const frame_t *h) {
    unsigned long long v = 0;
    for (int i = 0; i < 8; i++) v |= (unsigned long long)h->p[16 + i] << (8 * i);
    return v;
}

static int kind_at(const frame_t *h, int i) {
    return i % 2 ? h->p[3 + i / 2] >> 4 : h->p[3 + i / 2] & 0x0F;
}

/* Waits for the n-th frame of the type to slot 1 */
static int wait_frames(uint8_t type, int n) {
    return WAIT_UNTIL(count_type(1, type) >= n, 10000);
}

static int post_states(const char *json) {
    cJSON *j = cJSON_Parse(json);
    int n = rf_ha_states_set(j, NULL);
    cJSON_Delete(j);
    return n;
}

static unsigned u16(const uint8_t *p) {
    return p[0] | (p[1] << 8);
}

static uint8_t value_frame(const char *dev, int idx, int kind, unsigned value, const char *label) {
    uint8_t p[25] = {0};
    memcpy(p, dev, strnlen(dev, 4));
    p[4] = (uint8_t)idx;
    p[5] = (uint8_t)kind;
    p[6] = (uint8_t)(value & 0xFF);
    p[7] = (uint8_t)(value >> 8);
    memcpy(&p[8], label, strnlen(label, 17));
    s_cmds = 0;
    s_dev[0] = s_cmd[0] = s_cmd_id[0] = s_value[0] = '\0';
    return rf_ha_value(1, p);
}

static int s_fail;
#define CHECK(cond, msg) do { if (!(cond)) { printf("[-] %s\n", msg); s_fail = 1; } else printf("[+] %s\n", msg); } while (0)

#define LONG_LABEL "Scene: evening reading light"           /* 28 bytes: a second text frame */
#define LONG_OPTION "Living room speaker group, all rooms"  /* 36 bytes */
#define AREA "Hol \xc8\x99i sc\xc4\x83ri"                    /* "Hol și scări": UTF-8 */

static const char *ha_dev(const char *id, const char *exported) {
    static char buf[2][2048];
    static int k;
    char *b = buf[k++ & 1];
    snprintf(b, 2048,
             "{\"id\": \"%s\", \"name\": \"Lamp %s\", \"type\": \"HomeAssistant\", \"group\": \"light\", \"area\": \"" AREA "\","
             " \"ha\": {\"key\": \"k%s\", \"exported\": %s}, \"commands\": ["
             "{\"id\": \"c1\", \"name\": \"PowerToggle\", \"label\": \"Toggle\", \"kind\": \"switch\", \"transport\": \"ha\", \"icon\": \"mute\"},"
             "{\"id\": \"c2\", \"name\": \"Brightness\", \"label\": \"Brightness\", \"kind\": \"slider\", \"transport\": \"ha\"},"
             "{\"id\": \"c3\", \"name\": \"Input\", \"label\": \"Source\", \"kind\": \"select\", \"class\": \"input\", \"transport\": \"ha\","
             " \"options\": [\"HDMI 1\", \"" LONG_OPTION "\"]},"
             "{\"id\": \"c4\", \"name\": \"Scene\", \"label\": \"" LONG_LABEL "\", \"kind\": \"button\", \"transport\": \"ha\"}]}",
             id, id, id, exported);
    return b;
}

/* ---- a plugin's sliders and selects ---- */

#define AC_MANIFEST_FILE "/data/harmony/plugins/ac/manifest.json"
#define AC_RANGE ", \"range\": [16, 30], \"step\": 0.5, \"unit\": \"\\u00b0C\""
#define AC_MANIFEST(options) AC_MANIFEST_WITH("{\"name\": \"Temperature\", \"kind\": \"slider\"" AC_RANGE "},", options)
#define AC_MANIFEST_WITH(temperature, options) \
    "{\"id\": \"ac\", \"version\": \"1\", \"device_definition\": {\"default_commands\": [" \
    "{\"name\": \"PowerOn\"}," \
    temperature \
    "{\"name\": \"Mode\", \"kind\": \"select\", \"stateField\": \"mode\", \"options\": [" options "]}," \
    "{\"name\": \"Vane\", \"kind\": \"select\", \"options\": [\"Up\", \"Down\"]}," \
    "{\"name\": \"Fan\", \"kind\": \"slider\", \"stateField\": \"volume\"}]}}"

/* A TV, the plugin device, a Home Assistant lamp, an amplifier, and a Combined device with two
 * commands of one name. "label", "group", "area" and the class "input" say something for a Home
 * Assistant device only. */
static void write_plugin_devices(void) {
    static char devs[8192];
    snprintf(devs, sizeof(devs),
             "{\"devices\": [{\"id\": \"1\", \"name\": \"TV\", \"commands\": [{\"name\": \"Play\"}]},"
             "{\"id\": \"2\", \"name\": \"AC\", \"type\": \"plugin:ac\", \"group\": \"x\", \"area\": \"y\", \"stateSource\": \"plugin\","
             " \"commands\": [{\"name\": \"PowerOn\", \"icon\": \"power\"}, {\"name\": \"Temperature\", \"label\": \"no\"},"
             " {\"id\": \"m\", \"name\": \"Mode\", \"class\": \"input\"}, {\"name\": \"Vane\"}, {\"name\": \"Fan\"},"
             " {\"name\": \"Odd\", \"kind\": \"switch\"}]},"
             " %s, {\"id\": \"4\", \"name\": \"Amp\", \"commands\": [\"Mute\"]},"
             "{\"id\": \"5\", \"name\": \"Both\", \"type\": \"Combined\", \"transports\": [\"ir\", \"plugin\"], \"plugins\": [\"ac\"],"
             " \"commands\": [{\"name\": \"Mode\", \"transport\": \"ir\"},"
             " {\"name\": \"Mode\", \"transport\": \"plugin\", \"keyCode\": \"PLUGIN:ac:Mode\"}]}]}",
             ha_dev("3", "true"));
    write_file("/data/harmony/config/devices.json", devs);
}

/* The remote's thousandths for each half degree of the AC's slider: the plugin gets that half degree */
static int every_half_degree_arrives(void) {
    for (int i = 0; i <= 28; i++) {
        char want[16];
        snprintf(want, sizeof(want), "%g", 16 + i * 0.5);
        const unsigned thousandths = (unsigned)(i * 1000.0 / 28 + 0.5);
        if (value_frame("2", 1, RF_HA_KIND_SLIDER, thousandths, "Temperature") == RF_HA_VALUE_SENT && s_cmds == 1 &&
            strcmp(s_dev, "2") == 0 && strcmp(s_cmd, "Temperature") == 0 && strcmp(s_value, want) == 0) continue;
        printf("    %u thousandths: \"%s\", not %s\n", thousandths, s_value, want);
        return 0;
    }
    return 1;
}

static void push_again(void) {
    g_config_version = 7; /* it is in some frames */
    run_push();
}

static frame_t s_kept[3][MAX_FRAMES];
static int s_kept_count[3];

static void keep_frames(void) {
    memcpy(s_kept, s_frames, sizeof(s_kept));
    memcpy(s_kept_count, s_frame_count, sizeof(s_kept_count));
}

/* 1 when the slot got the same frames as at keep_frames(), byte for byte */
static int same_frames(int slot) {
    if (s_frame_count[slot] != s_kept_count[slot]) {
        printf("    slot %d: %d frames, had %d\n", slot, s_frame_count[slot], s_kept_count[slot]);
        return 0;
    }
    for (int i = 0; i < s_frame_count[slot]; i++) {
        const frame_t *now = &s_frames[slot][i], *had = &s_kept[slot][i];
        if (now->type == had->type && memcmp(now->p, had->p, sizeof(now->p)) == 0) continue;
        printf("    slot %d: frame %d differs, type %02x, had %02x\n", slot, i, now->type, had->type);
        return 0;
    }
    return 1;
}

/* The page of the device at that place of the remote's list, NULL for none */
static const frame_t *page_of(int slot, int dev) {
    const frame_t *h;
    for (int i = 0; (h = nth_type(slot, RF_MSG_HA_DEVICE, i)) != NULL; i++)
        if (h->p[0] == dev) return h;
    return NULL;
}

/* The label of a command in RF_MSG_DEVICE_CMD_CHUNK is this one */
static int label_is(int slot, int dev, int cmd, const char *label) {
    const frame_t *c;
    for (int i = 0; (c = nth_type(slot, RF_MSG_DEVICE_CMD_CHUNK, i)) != NULL; i++)
        if (c->p[0] == dev && c->p[1] == cmd) return strncmp((const char *)&c->p[3], label, 22) == 0;
    return 0;
}


/* The file that says which rows of slot 1's device pages show a reported state has this line */
static int row_shows_state(const char *line) {
    char text[4096];
    FILE *f = fopen("/data/harmony/rf_ui_targets_1.txt", "r");
    size_t n = f ? fread(text, 1, sizeof(text) - 1, f) : 0;
    if (f) fclose(f);
    text[n] = '\0';
    return strstr(text, line) != NULL;
}

/* An air conditioner of the plugin, then lamps of Home Assistant with 18 text frames each: group, area and
 * the 16 options of an effect list. The first lamp's label takes 2 more. */
static void write_lamps_and_ac(int lamps) {
    char *devs = malloc(65536);
    strcpy(devs, "{\"devices\": [{\"id\": \"2\", \"name\": \"AC\", \"type\": \"plugin:ac\", \"commands\": ["
                 "{\"name\": \"Temperature\"}, {\"name\": \"Mode\"}, {\"name\": \"" LONG_LABEL "\"}]}");
    for (int i = 0; i < lamps; i++) {
        sprintf(devs + strlen(devs), ",{\"id\": \"%d\", \"name\": \"Lamp %d\", \"type\": \"HomeAssistant\", \"group\": \"light\","
                " \"area\": \"Hall\", \"ha\": {\"key\": \"l%d\"}, \"commands\": [{\"name\": \"Effect\", \"label\": \"%s\","
                " \"kind\": \"select\", \"transport\": \"ha\", \"options\": [", 10 + i, i, i, i ? "Effect" : LONG_LABEL);
        for (int k = 0; k < 16; k++) sprintf(devs + strlen(devs), "%s\"Effect %d\"", k ? "," : "", k);
        strcat(devs, "]}]}");
    }
    strcat(devs, "]}");
    write_file("/data/harmony/config/devices.json", devs);
    free(devs);
}

/* The texts of slot 1's devices from the second on, the lamps, are the same as at keep_frames() */
static int same_lamp_texts(void) {
    int k = 0;
    for (int i = 0; i < s_frame_count[1]; i++) {
        const frame_t *now = &s_frames[1][i];
        if (now->type != RF_MSG_HA_TEXT || now->p[1] == 0) continue;
        while (k < s_kept_count[1] && s_kept[1][k].type != RF_MSG_HA_TEXT) k++;
        if (k >= s_kept_count[1] || memcmp(now->p, s_kept[1][k++].p, sizeof(now->p)) != 0) return 0;
    }
    while (k < s_kept_count[1] && s_kept[1][k].type != RF_MSG_HA_TEXT) k++;
    return k == s_kept_count[1];
}

/* With little room for texts, a plugin's are left out and never a Home Assistant device's */
static void test_plugin_budget(void) {
    const uint32_t was_caps = g_remote_versions[0].caps;
    const uint8_t was_caps9 = g_remote_versions[0].caps9;
    write_file("/data/harmony/remote_slot1_map.json", "{\"activities\": {}}");
    write_file("/data/harmony/config/activities.json", "{\"activities\": []}");
    write_file(AC_MANIFEST_FILE, AC_MANIFEST("\"Auto\", \"Cool\""));
    g_remote_versions[0].caps9 |= RF_CAP9_HA_CLIMATE;
    /* 14 lamps leave 1 frame, 15 lamps none and not even their areas, 13 enough for all */
    static const struct { int lamps, areas, ranges, ac_options, ac_label; } k_cases[] = {
        { 13, 13, 1, 2, 2 }, { 14, 14, 1, 0, 0 }, { 15, 0, 0, 0, 0 },
    };
    char txt[512];
    for (size_t c = 0; c < sizeof(k_cases) / sizeof(k_cases[0]); c++) {
        write_lamps_and_ac(k_cases[c].lamps);
        g_remote_versions[0].caps &= ~(uint32_t)RF_CAP_PLUGIN_CONTROLS;
        push_again();
        keep_frames();
        g_remote_versions[0].caps |= RF_CAP_PLUGIN_CONTROLS;
        push_again();
        const frame_t *ac = page_of(1, 0);
        int texts = count_type(1, RF_MSG_HA_TEXT);
        int fits = k_cases[c].ac_options > 0;
        printf("    %d lamps: %d text frames, %d areas\n", k_cases[c].lamps, texts, count_text(1, RF_HA_TEXT_AREA));
        CHECK(ac && texts <= RF_HA_TEXT_FRAMES_MAX && same_lamp_texts() && count_text(1, RF_HA_TEXT_AREA) == k_cases[c].areas,
              "plugin budget: the lamps get the texts they have without the plugin's page");
        CHECK(ac && count_text(1, RF_HA_TEXT_RANGE) == k_cases[c].ranges &&
              kind_at(ac, 0) == (k_cases[c].ranges ? RF_HA_KIND_SLIDER : RF_HA_KIND_NOT_SENDABLE),
              "plugin budget: its range goes while there is room, else the slider is 0xF");
        CHECK(ac && kind_at(ac, 1) == (fits ? RF_HA_KIND_SELECT : RF_HA_KIND_NOT_SENDABLE) &&
              ha_text(1, RF_HA_TEXT_OPTION, 0, 1, 1, txt, sizeof(txt)) == (fits ? 1 : 0) &&
              ha_text(1, RF_HA_TEXT_LABEL, 0, 2, 0, txt, sizeof(txt)) == k_cases[c].ac_label,
              "plugin budget: so do its options and its long label");
    }
    unlink(AC_MANIFEST_FILE);
    g_remote_versions[0].caps = was_caps;
    g_remote_versions[0].caps9 = was_caps9;
}

static void test_plugin_pages(void) {
    const uint32_t was_caps = g_remote_versions[0].caps;
    const uint8_t was_caps9 = g_remote_versions[0].caps9;
    char txt[512];
    g_remote_versions[0].caps9 |= RF_CAP9_HA_CLIMATE;
    write_plugin_devices();
    /* the lamp first, then the plugin device, then the TV, the amplifier and the Combined one */
    write_file("/data/harmony/remote_slot1_map.json", "{\"activities\": {}, \"deviceOrder\": [\"3\", \"2\", \"1\"]}");
    write_file("/data/harmony/config/activities.json",
               "{\"activities\": [{\"id\": \"1\", \"name\": \"Cool\", \"deviceIds\": [\"1\", \"2\", \"3\"],"
               " \"startSequence\": [{\"type\": \"Command\", \"deviceId\": \"1\", \"command\": \"Play\"}]}]}");

    /* remotes without the capability: the manifest changes no byte */
    unlink(AC_MANIFEST_FILE);
    push_again();
    keep_frames();
    CHECK(count_type(1, RF_MSG_HA_DEVICE) == 1 && page_of(1, 0), "plugin: only the lamp has a page without the capability");
    write_file(AC_MANIFEST_FILE, AC_MANIFEST("\"Auto\", \"Cool\""));
    push_again();
    CHECK(same_frames(1) && same_frames(2), "plugin: sliders in the manifest change no frame for remotes without the capability");
    g_remote_versions[0].caps9 &= (uint8_t)~RF_CAP9_HA_CLIMATE;
    push_again();
    keep_frames();
    g_remote_versions[0].caps |= RF_CAP_PLUGIN_CONTROLS;
    push_again();
    CHECK(same_frames(1), "plugin: nor for one that lacks the ranges");
    g_remote_versions[0].caps = was_caps;
    g_remote_versions[0].caps9 |= RF_CAP9_HA_CLIMATE;
    push_again();
    keep_frames();

    /* one with it */
    g_remote_versions[0].caps |= RF_CAP_PLUGIN_CONTROLS;
    push_again();
    CHECK(same_frames(2), "plugin: the other remote gets the same as before");
    static const uint8_t same_types[] = { RF_MSG_DEVICE_LIST_CHUNK, RF_MSG_ACT_DEVICES_CHUNK, RF_MSG_DEVICE_CMD_CHUNK,
                                          RF_MSG_DEVICE_CMD_ICONS, RF_MSG_STEP_LIST_CHUNK };
    int same = 1;
    for (size_t k = 0; k < sizeof(same_types); k++) {
        int had = 0;
        for (int i = 0; i < s_kept_count[1]; i++) {
            if (s_kept[1][i].type != same_types[k]) continue;
            const frame_t *now = nth_type(1, same_types[k], had++);
            if (!now || memcmp(now->p, s_kept[1][i].p, sizeof(now->p)) != 0) same = 0;
        }
        if (had == 0 || had != count_type(1, same_types[k])) same = 0;
    }
    CHECK(same, "plugin: its place in the lists, its labels, icons and Warmup step stay as they were");
    int warmups = 0;
    const frame_t *step;
    for (int i = 0; (step = nth_type(1, RF_MSG_STEP_LIST_CHUNK, i)) != NULL; i++)
        warmups += strncmp((const char *)&step->p[14], "Warmup", 7) == 0;
    CHECK(warmups == 2, "plugin: Warmup steps for the TV and the plugin device, none for the lamp");

    const frame_t *lamp = page_of(1, 0), *ac = page_of(1, 1), *both = page_of(1, 4);
    CHECK(count_type(1, RF_MSG_HA_DEVICE) == 3 && lamp && ac && both, "plugin: pages for the lamp, the plugin device and the Combined one");
    CHECK(lamp && lamp->p[1] == 0 && ac && ac->p[1] == RF_HA_DEV_PLUGIN && both && both->p[1] == RF_HA_DEV_PLUGIN,
          "plugin: the flag on its pages only");
    CHECK(ac && ac->p[2] == 6 && kind_at(ac, 0) == RF_HA_KIND_BUTTON && kind_at(ac, 1) == RF_HA_KIND_SLIDER &&
          kind_at(ac, 2) == RF_HA_KIND_SELECT && kind_at(ac, 3) == RF_HA_KIND_SELECT && kind_at(ac, 4) == RF_HA_KIND_SLIDER &&
          kind_at(ac, 5) == RF_HA_KIND_BUTTON, "plugin: the kinds of the manifest, every other command a button");
    CHECK(ac && fields_of(ac) == (RF_HA_FIELD_LEVEL << 3 | RF_HA_FIELD_MODE << 6 | RF_HA_FIELD_VOLUME << 12),
          "plugin: the fields level, mode, none and volume");
    CHECK(both && kind_at(both, 0) == RF_HA_KIND_BUTTON && kind_at(both, 1) == RF_HA_KIND_SELECT,
          "plugin: of a Combined device's two commands the plugin's is the select");
    CHECK(label_is(1, 1, 1, "Temperature") && label_is(1, 0, 0, "Toggle"), "plugin: its commands go by their name, the lamp's by their label");
    CHECK(count_text(1, RF_HA_TEXT_GROUP) == 1 && ha_text(1, RF_HA_TEXT_GROUP, 0, 0, 0, txt, sizeof(txt)) == 1 &&
          count_text(1, RF_HA_TEXT_AREA) == 1, "plugin: group and area only for the lamp");
    CHECK(ha_text(1, RF_HA_TEXT_RANGE, 1, 1, 0, txt, sizeof(txt)) == 1 && strcmp(txt, "16 30 0.5 \xc2\xb0""C") == 0 &&
          count_text(1, RF_HA_TEXT_RANGE) == 1, "plugin: the range of the temperature, none for a percentage");
    CHECK(ha_text(1, RF_HA_TEXT_OPTION, 1, 2, 1, txt, sizeof(txt)) == 1 && strcmp(txt, "Cool") == 0 &&
          ha_text(1, RF_HA_TEXT_OPTION, 4, 1, 0, txt, sizeof(txt)) == 1 && strcmp(txt, "Auto") == 0,
          "plugin: the options of its selects");
    g_remote_versions[0].caps |= RF_CAP_UI_STATE;
    push_again();
    CHECK(row_shows_state("\t2\tPowerOn\n") && row_shows_state("\t2\tOdd\n") && !row_shows_state("\tTemperature\n") &&
          !row_shows_state("\tMode\n"), "plugin: its plain buttons keep their state mark, its sliders and selects have none");
    g_remote_versions[0].caps = was_caps | RF_CAP_PLUGIN_CONTROLS;
    push_again();

    /* the page the remote holds, and a manifest that changes without a change of devices.json */
    rf_ha_bridge_set(0);
    CHECK(value_frame("3", 1, RF_HA_KIND_SLIDER, 500, "Brightness") == RF_HA_VALUE_NO_BRIDGE && s_cmds == 0,
          "plugin: without the bridge the lamp takes no value");
    CHECK(value_frame("2", 2, RF_HA_KIND_SELECT, 1, "Mode") == RF_HA_VALUE_SENT && strcmp(s_cmd_id, "m") == 0 &&
          strcmp(s_value, "\"Cool\"") == 0, "plugin: ... a select of a plugin does, by the text of the option");
    CHECK(every_half_degree_arrives(), "plugin: a slider's thousandths become its own unit, on the nearest step");
    CHECK(value_frame("2", 1, RF_HA_KIND_SLIDER, 1001, "Temperature") == RF_HA_VALUE_OUT_OF_RANGE && s_cmds == 0,
          "plugin: more than the whole range is refused");
    CHECK(value_frame("2", 4, RF_HA_KIND_SLIDER, 256, "Fan") == RF_HA_VALUE_SENT && strcmp(s_value, "26") == 0 &&
          value_frame("2", 4, RF_HA_KIND_SLIDER, 1000, "Fan") == RF_HA_VALUE_SENT && strcmp(s_value, "100") == 0,
          "plugin: a percentage goes as 0 to 100");
    CHECK(s_tr[0] == '\0' && s_plug[0] == '\0', "plugin: its own device names no transport");
    CHECK(value_frame("5", 1, RF_HA_KIND_SELECT, 0, "Mode") == RF_HA_VALUE_SENT && strcmp(s_value, "\"Auto\"") == 0 &&
          strcmp(s_tr, "plugin") == 0 && strcmp(s_plug, "ac") == 0,
          "plugin: a Combined device's select names its plugin, not the infrared command of that name");
    CHECK(value_frame("5", 0, RF_HA_KIND_SELECT, 0, "Mode") == RF_HA_VALUE_NO_COMMAND && s_cmds == 0,
          "plugin: ... which takes no value");
    CHECK(value_frame("1", 0, RF_HA_KIND_SLIDER, 5, "Play") == RF_HA_VALUE_NO_COMMAND && s_cmds == 0,
          "plugin: a device without a page takes no value");
    write_file(AC_MANIFEST_FILE, AC_MANIFEST("\"Cool\", \"Auto\", \"Dry\""));
    CHECK(value_frame("2", 2, RF_HA_KIND_SELECT, 1, "Mode") == RF_HA_VALUE_NO_COMMAND && s_cmds == 0,
          "plugin: another manifest since the push: refused");
    push_again();
    CHECK(value_frame("2", 2, RF_HA_KIND_SELECT, 1, "Mode") == RF_HA_VALUE_SENT && strcmp(s_value, "\"Auto\"") == 0,
          "plugin: ... until the next push");

    /* screen_buttons: a command of its own, one with a fixed value, another device's, the two of one name */
    write_file("/data/harmony/remote_slot1_map.json",
               "{\"activities\": {}, \"devices\": {\"2\": {\"screen_buttons\": ["
               "{\"label\": \"Warmth\", \"command\": \"Temperature\"},"
               "{\"label\": \"22\", \"deviceId\": \"2\", \"command\": \"Temperature\", \"value\": 22},"
               "{\"label\": \"TV\", \"deviceId\": \"1\", \"command\": \"Play\"}]},"
               "\"5\": {\"screen_buttons\": ["
               "{\"label\": \"A\", \"deviceId\": \"5\", \"command\": \"Mode\", \"transport\": \"ir\"},"
               "{\"label\": \"B\", \"deviceId\": \"5\", \"command\": \"Mode\", \"transport\": \"plugin\", \"plugin\": \"ac\"}]}}}");
    push_again();
    ac = page_of(1, 1);
    both = page_of(1, 3);
    CHECK(ac && ac->p[1] == (RF_HA_DEV_OWN_ORDER | RF_HA_DEV_PLUGIN) && ac->p[2] == 3 && kind_at(ac, 0) == RF_HA_KIND_SLIDER &&
          kind_at(ac, 1) == RF_HA_KIND_BUTTON && kind_at(ac, 2) == RF_HA_KIND_BUTTON && fields_of(ac) == RF_HA_FIELD_LEVEL,
          "plugin: screen_buttons: a slider; a fixed value and another device's command are buttons");
    CHECK(both && kind_at(both, 0) == RF_HA_KIND_BUTTON && kind_at(both, 1) == RF_HA_KIND_SELECT,
          "plugin: screen_buttons: the transport tells the two commands of one name apart");

    unlink(AC_MANIFEST_FILE);
    push_again();
    CHECK(count_type(1, RF_MSG_HA_DEVICE) == 1 && page_of(1, 1) == NULL, "plugin: plain buttons again without the plugin");
    g_remote_versions[0].caps = was_caps;
    g_remote_versions[0].caps9 = was_caps9;
}

/* ---- the states of plugin devices ---- */

static int s_live_sv[2];
static pthread_t s_live_thread;

/* The remotes' radio outside a push, until radio_stop() */
static void radio_start(void) {
    if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, s_live_sv) != 0) { perror("socketpair"); exit(1); }
    memset(s_frame_count, 0, sizeof(s_frame_count));
    s_stop = 0;
    g_rf_fd = s_live_sv[0];
    s_radio_fd = s_live_sv[1];
    test_thread(&s_live_thread, NULL, radio_worker, NULL);
}

static void radio_stop(void) {
    settle();
    s_stop = 1;
    shutdown(s_live_sv[0], SHUT_RDWR);
    pthread_join(s_live_thread, NULL);
    close(s_live_sv[0]);
    close(s_live_sv[1]);
    g_rf_fd = -1;
}

/* The latest state the slot got of a device with a one-digit id, NULL for none */
static const frame_t *last_state(int slot, char id) {
    const frame_t *found = NULL, *h;
    for (int i = 0; (h = nth_type(slot, RF_MSG_HA_STATE, i)) != NULL; i++)
        if (h->p[0] == id && !h->p[1]) found = h;
    return found;
}

/* Slot 1 got one state more than before, and not one too many */
static int one_more_state(int before) {
    settle();
    return count_type(1, RF_MSG_HA_STATE) == before + 1;
}

/* A plugin's light: its white and colour on the page, their values in kelvin and degrees, their state */
static void test_plugin_light(void) {
    const uint32_t was_caps = g_remote_versions[0].caps;
    const uint8_t was_caps9 = g_remote_versions[0].caps9;
    g_remote_versions[0].caps |= RF_CAP_HA_DEVICES | RF_CAP_PLUGIN_CONTROLS;
    g_remote_versions[0].caps9 |= RF_CAP9_HA_CLIMATE;
    write_file("/data/harmony/remote_slot1_map.json", "{\"activities\": {}}");
    write_file("/data/harmony/config/devices.json",
               "{\"devices\": [{\"id\": \"2\", \"name\": \"Strip\", \"type\": \"plugin:ac\", \"stateSource\": \"plugin\", \"commands\": ["
               "{\"name\": \"Brightness\"}, {\"name\": \"White\"}, {\"name\": \"Color\"}]}]}");
#define LIGHT_MANIFEST(range) "{\"id\": \"ac\", \"version\": \"1\", \"device_definition\": {\"default_commands\": [" \
        "{\"name\": \"Brightness\", \"kind\": \"slider\"}," \
        "{\"name\": \"White\", \"kind\": \"slider\", \"stateField\": \"color_temp\", \"range\": " range "}," \
        "{\"name\": \"Color\", \"kind\": \"slider\", \"stateField\": \"hue\"}]}}"
#define ST_STRIP(fields) "[{\"device\":\"2\",\"source\":\"plugin\",\"available\":true,\"power\":\"on\",\"level\":0.5," fields "}]"
    write_file(AC_MANIFEST_FILE, LIGHT_MANIFEST("[2000, 6500]"));
    s_daemon_bridge = 0;
    s_daemon_states = NO_STATES;
    push_again();
    const frame_t *page = page_of(1, 0);
    CHECK(page && page->p[1] == RF_HA_DEV_PLUGIN && page->p[2] == 3 && kind_at(page, 1) == RF_HA_KIND_SLIDER &&
          kind_at(page, 2) == RF_HA_KIND_SLIDER &&
          fields_of(page) == (RF_HA_FIELD_LEVEL | RF_HA_FIELD_COLOR_TEMP << 3 | RF_HA_FIELD_HUE << 6),
          "plugin light: sliders for the level, the white and the colour");
    CHECK(count_text(1, RF_HA_TEXT_RANGE) == 0, "plugin light: no range as text, it goes with the state");

    static const struct { int cmd; const char *name; unsigned thousandths; const char *want; } k_values[] = {
        { 1, "White", 0, "2000" }, { 1, "White", 250, "3125" }, { 1, "White", 1000, "6500" },
        { 2, "Color", 0, "0" }, { 1, "White", 252, "3134" }, { 2, "Color", 131, "47" },
        { 2, "Color", 333, "120" }, { 2, "Color", 667, "240" }, { 2, "Color", 1000, "360" },
    };
    int arrived = 1;
    for (size_t i = 0; i < sizeof(k_values) / sizeof(k_values[0]); i++) {
        if (value_frame("2", k_values[i].cmd, RF_HA_KIND_SLIDER, k_values[i].thousandths, k_values[i].name) == RF_HA_VALUE_SENT &&
            s_cmds == 1 && strcmp(s_cmd, k_values[i].name) == 0 && strcmp(s_value, k_values[i].want) == 0) continue;
        printf("    %s %u: \"%s\", not %s\n", k_values[i].name, k_values[i].thousandths, s_value, k_values[i].want);
        arrived = 0;
    }
    CHECK(arrived, "plugin light: a drag arrives in kelvin and in degrees, without the bridge");

    radio_start();
    rf_ha_reset();
    rf_ha_start();
    int n = count_type(1, RF_MSG_HA_STATE);
    post_states(ST_STRIP("\"color_temp\":0.25,\"hue\":null"));
    int came = one_more_state(n);
    const frame_t *st = last_state(1, '2');
    CHECK(came && st && u16(&st->p[6]) == 500 && u16(&st->p[12]) == 250 && u16(&st->p[14]) == RF_HA_LEVEL_NONE &&
          u16(&st->p[16]) == 2000 && u16(&st->p[18]) == 6500, "plugin light: in white, with the manifest's range in kelvin");
    n = count_type(1, RF_MSG_HA_STATE);
    post_states(ST_STRIP("\"color_temp\":null,\"hue\":0.5"));
    came = one_more_state(n);
    st = last_state(1, '2');
    CHECK(came && st && u16(&st->p[12]) == RF_HA_LEVEL_NONE && u16(&st->p[14]) == 500 && u16(&st->p[16]) == 2000,
          "plugin light: in colour");
    /* an update of the plugin: the remote shows the white in the new kelvin */
    rf_ha_tick(); /* the first look at the files after the start */
    usleep(200000);
    n = count_type(1, RF_MSG_HA_STATE);
    write_file(AC_MANIFEST_FILE, LIGHT_MANIFEST("[2700, 10000]"));
    rf_ha_tick();
    came = one_more_state(n);
    st = last_state(1, '2');
    CHECK(came && st && u16(&st->p[14]) == 500 && u16(&st->p[16]) == 2700 && u16(&st->p[18]) == 10000,
          "plugin light: another range in the manifest alone goes out");
    int low = value_frame("2", 1, RF_HA_KIND_SLIDER, 0, "White") == RF_HA_VALUE_SENT && strcmp(s_value, "2700") == 0;
    CHECK(low && value_frame("2", 1, RF_HA_KIND_SLIDER, 1000, "White") == RF_HA_VALUE_SENT && strcmp(s_value, "10000") == 0,
          "plugin light: and a drag counts in it");
    radio_stop();
    unlink(AC_MANIFEST_FILE);
    g_remote_versions[0].caps = was_caps;
    g_remote_versions[0].caps9 = was_caps9;
}

#define ST_AC(more) "{\"device\":\"2\",\"source\":\"plugin\",\"available\":true,\"power\":\"unknown\",\"level\":0.393," \
                    "\"volume\":0.5,\"mode\":\"Cool\"" more "}"
#define ST_LAMP "{\"device\":\"3\",\"source\":\"ha\",\"available\":true,\"power\":\"on\",\"level\":0.5}"
#define ST_TV "{\"device\":\"1\",\"source\":\"plugin\",\"available\":true,\"power\":\"on\",\"volume\":0.1}"

static void test_plugin_states(void) {
    const uint32_t was_caps[2] = { g_remote_versions[0].caps, g_remote_versions[1].caps };
    const uint8_t was_caps9[2] = { g_remote_versions[0].caps9, g_remote_versions[1].caps9 };
    /* slot 2: a remote from before the pages of plugins */
    for (int i = 0; i < 2; i++) {
        g_remote_versions[i].caps |= RF_CAP_HA_DEVICES;
        g_remote_versions[i].caps9 |= RF_CAP9_HA_CLIMATE;
    }
    g_remote_versions[0].caps |= RF_CAP_PLUGIN_CONTROLS;
    g_remote_versions[1].caps &= ~(uint32_t)RF_CAP_PLUGIN_CONTROLS;
    write_plugin_devices();
    write_file("/data/harmony/remote_slot1_map.json", "{\"activities\": {}}");
    write_file(AC_MANIFEST_FILE, AC_MANIFEST("\"Auto\", \"Cool\""));
    s_daemon_bridge = 1;
    s_daemon_states = NO_STATES;
    push_again();

    /* hub_rf starts again: hub_daemon's list */
    radio_start();
    rf_ha_reset();
    s_daemon_states = "{\"ok\":true,\"devices\":[" ST_TV "," ST_AC(",\"assumed\":true") "," ST_LAMP "]}";
    rf_ha_start();
    wait_frames(RF_MSG_HA_STATE, 2);
    settle();
    const frame_t *ac = last_state(1, '2');
    CHECK(count_type(1, RF_MSG_HA_STATE) == 2 && ac && last_state(1, '3') && !last_state(1, '1'),
          "plugin state: the page's device and the lamp, not a plugin device without a page");
    CHECK(ac && ac->p[4] == 1 && ac->p[5] == RF_HA_STATE_UNKNOWN && u16(&ac->p[6]) == 393 && u16(&ac->p[8]) == 500 &&
          ac->p[20] == 1 && ac->p[21] == RF_HA_INPUT_NONE && ac->p[24] == RF_HA_STATE_ASSUMED,
          "plugin state: level, volume, the index of the mode, assumed");
    CHECK(last_state(1, '3') && last_state(1, '3')->p[24] == 0, "plugin state: the lamp's is not assumed");
    CHECK(count_type(2, RF_MSG_HA_STATE) == 1 && last_state(2, '3'), "plugin state: an older remote gets the lamp's only");

    int n = count_type(1, RF_MSG_HA_STATE);
    CHECK(post_states("[" ST_AC("") "]") == 1 && one_more_state(n) && last_state(1, '2')->p[24] == 0 &&
          u16(&last_state(1, '2')->p[6]) == 393, "plugin state: confirmed now, the same values: it goes");
    CHECK(post_states("[" ST_AC("") "]") == 0, "plugin state: the same again: nothing changed");

    /* another range and other options in the manifest, devices.json as it was */
    rf_ha_tick(); /* the first look at the files after the start */
    settle();
    n = count_type(1, RF_MSG_HA_STATE);
    write_file(AC_MANIFEST_FILE, AC_MANIFEST("\"Cool\", \"Auto\", \"Dry\""));
    rf_ha_tick();
    CHECK(one_more_state(n) && u16(&last_state(1, '2')->p[6]) == RF_HA_LEVEL_NONE && last_state(1, '2')->p[20] == RF_HA_INPUT_NONE &&
          u16(&last_state(1, '2')->p[8]) == 500, "plugin state: another manifest since the push: no target, no mode");
    write_file(AC_MANIFEST_FILE, AC_MANIFEST("\"Auto\", \"Cool\""));
    rf_ha_tick();
    CHECK(one_more_state(n + 1) && u16(&last_state(1, '2')->p[6]) == 393 && last_state(1, '2')->p[20] == 1,
          "plugin state: ... and back with the page the remote holds");

    /* the remote still reads the level as degrees when the manifest has no range any more */
    static const char *const k_no_range[] = {
        AC_MANIFEST_WITH("{\"name\": \"Temperature\", \"kind\": \"slider\"},", "\"Auto\", \"Cool\""),
        AC_MANIFEST_WITH("", "\"Auto\", \"Cool\""),
        "{\"id\": \"ac\", \"version\": \"2\", \"device_definition\": {\"default_commands\": []}}",
    };
    static const char *const k_no_range_name[] = {
        "plugin state: the slider is a percentage since the push: no target",
        "plugin state: the slider is gone since the push: no target",
        "plugin state: no slider and no select since the push: no target",
    };
    for (int i = 0; i < 3; i++) {
        n = count_type(1, RF_MSG_HA_STATE);
        write_file(AC_MANIFEST_FILE, k_no_range[i]);
        rf_ha_tick();
        CHECK(one_more_state(n) && u16(&last_state(1, '2')->p[6]) == RF_HA_LEVEL_NONE, k_no_range_name[i]);
        write_file(AC_MANIFEST_FILE, AC_MANIFEST("\"Auto\", \"Cool\""));
        rf_ha_tick();
        CHECK(one_more_state(n + 1) && u16(&last_state(1, '2')->p[6]) == 393, "plugin state: ... and back");
    }
    /* the same for a device that reports nothing but the level */
    n = count_type(1, RF_MSG_HA_STATE);
    post_states("[{\"device\":\"2\",\"source\":\"plugin\",\"available\":true,\"power\":\"unknown\",\"level\":0.393}]");
    CHECK(one_more_state(n) && u16(&last_state(1, '2')->p[6]) == 393, "plugin state: only a level");
    write_file(AC_MANIFEST_FILE, k_no_range[0]);
    rf_ha_tick();
    CHECK(one_more_state(n + 1) && u16(&last_state(1, '2')->p[6]) == RF_HA_LEVEL_NONE,
          "plugin state: ... of a slider that is a percentage since the push: no target");
    write_file(AC_MANIFEST_FILE, AC_MANIFEST("\"Auto\", \"Cool\""));
    rf_ha_tick();
    one_more_state(n + 2);

    /* no report for 90 s (hub_daemon) */
    n = count_type(1, RF_MSG_HA_STATE);
    post_states("[{\"device\":\"2\",\"source\":\"plugin\",\"available\":false,\"power\":\"unknown\",\"level\":null,\"mode\":null}]");
    CHECK(one_more_state(n) && last_state(1, '2')->p[4] == 0 && u16(&last_state(1, '2')->p[6]) == RF_HA_LEVEL_NONE &&
          last_state(1, '2')->p[20] == RF_HA_INPUT_NONE && last_state(1, '2')->p[24] == 0, "plugin state: silent: no values");
    post_states("[" ST_AC(",\"assumed\":true") "]");
    one_more_state(n + 1);

    /* its state comes from somewhere else now: hub_daemon gives hub_rf no such state */
    char devs[8192];
    FILE *f = fopen("/data/harmony/config/devices.json", "r");
    size_t len = f ? fread(devs, 1, sizeof(devs) - 1, f) : 0;
    if (f) fclose(f);
    devs[len] = '\0';
    char *source = strstr(devs, "\"stateSource\": \"plugin\"");
    if (source) memcpy(source, "\"stateSource\": \"probe\" ", 23);
    strcat(devs, " ");
    write_file("/data/harmony/config/devices.json", devs);
    n = count_type(1, RF_MSG_HA_STATE);
    rf_ha_tick();
    ac = one_more_state(n) ? last_state(1, '2') : NULL;
    CHECK(source && ac && ac->p[4] == 0 && ac->p[5] == RF_HA_STATE_UNKNOWN && u16(&ac->p[6]) == RF_HA_LEVEL_NONE &&
          u16(&ac->p[8]) == RF_HA_LEVEL_NONE && ac->p[20] == RF_HA_INPUT_NONE && ac->p[24] == 0,
          "plugin state: another state source: its last values go");
    radio_stop();

    /* 64 Home Assistant and 32 other devices: a place for each */
    rf_ha_reset();
    char *many = malloc(32768);
    strcpy(many, "[");
    for (int i = 0; i < 96; i++)
        sprintf(many + strlen(many), "%s{\"device\":\"%d\",\"source\":\"%s\",\"available\":true}", i ? "," : "", 100 + i,
                i < 64 ? "ha" : "plugin");
    strcat(many, "]");
    CHECK(post_states(many) == 96, "plugin state: all 96 devices the Hub can have a state of are kept");
    free(many);
    settle();

    /* a remote with pages of plugin devices only: nothing about the bridge */
    rf_ha_reset();
    s_daemon_states = "{\"ok\":true,\"devices\":[" ST_AC("") "]}";
    write_file("/data/harmony/config/devices.json",
               "{\"devices\": [{\"id\": \"2\", \"name\": \"AC\", \"type\": \"plugin:ac\", \"stateSource\": \"plugin\","
               " \"commands\": [{\"name\": \"Temperature\"}, {\"name\": \"Mode\"}]}]}");
    push_again();
    CHECK(count_type(1, RF_MSG_HA_DEVICE) == 1 && count_type(1, RF_MSG_HA_BRIDGE) == 0 && last_state(1, '2') &&
          last_state(1, '2')->p[20] == 1, "plugin only: the push ends with its state, without the bridge");
    radio_start();
    s_icon_syncs = 0;
    write_file("/data/harmony/config/ha_icons.json", "{\"homeassistant\": \"mine.png\"}");
    rf_ha_icons_changed();
    rf_ha_bridge_set(0);
    rf_ha_heard(1);
    post_states("[" ST_AC(",\"assumed\":true") "]");
    CHECK(one_more_state(0) && count_type(1, RF_MSG_HA_BRIDGE) == 0 && s_icon_syncs == 0,
          "plugin only: the bridge leaves, an icon is chosen: only the state goes");
    radio_stop();

    unlink("/data/harmony/config/ha_icons.json");
    unlink(AC_MANIFEST_FILE);
    s_daemon_states = NO_STATES;
    for (int i = 0; i < 2; i++) {
        g_remote_versions[i].caps = was_caps[i];
        g_remote_versions[i].caps9 = was_caps9[i];
    }
}

int main(void) {
    char devs[8192];
    snprintf(devs, sizeof(devs),
             "{\"devices\": [{\"id\": \"1\", \"name\": \"TV\", \"commands\": [{\"name\": \"Play\", \"icon\": \"power\"}]}, %s, %s,"
             " {\"id\": \"4\", \"name\": \"Amp\", \"commands\": [\"Mute\"]}]}",
             ha_dev("2", "true"), ha_dev("3", "false"));
    write_file("/data/harmony/config/devices.json", devs);
    write_file("/data/harmony/config/activities.json",
               "{\"activities\": [{\"id\": \"1\", \"name\": \"Watch\", \"deviceIds\": [\"1\", \"2\", \"4\"]}]}");
    write_file("/data/harmony/remote_slot1_map.json", "{\"activities\": {}}");
    write_file("/data/harmony/remote_slot2_map.json", "{\"activities\": {}}");
    write_file("/data/harmony/remote_slot1_config.json", "{}");
    /* an icon chosen for the lights (docs/API.md 12.6): its stock id in RF_MSG_HA_BRIDGE */
    write_file("/data/harmony/config/ha_icons.json", "{\"ha_light\": \"bulb_on.png\", \"ha_fan\": \"nope.png\"}");
    write_file("/data/harmony/remote_slot2_config.json", "{}");

    for (int i = 0; i < 2; i++) {
        g_paired_remotes[i].slot = (uint8_t)(i + 1);
        g_paired_remotes[i].active = true;
        g_paired_remotes[i].heard = true;
        g_paired_remotes[i].model = REMOTE_MODEL_JUNIPER;
        g_paired_remotes[i].equad_id = RF_EQUAD_JUNIPER;
    }
    uint32_t base = RF_CAP_ACT_DEVICES | RF_CAP_LONG_NAMES | RF_CAP_DEVICE_CMDS | RF_CAP_BUTTON_ICONS |
                    RF_CAP_SWITCH_START | RF_CAP_ACT_UI_OPTS;
    g_remote_versions[0].caps = base | RF_CAP_HA_DEVICES;
    g_remote_versions[1].caps = base;
    g_remote_versions[0].caps9 = g_remote_versions[1].caps9 = RF_CAP9_DEVICE_ICONS;
    g_has_paired_device = true;
    g_remote_slot = 1;
    g_config_version = 7;
    rf_ha_reset();
    rf_ha_set_read_retry_ms(50);
    rf_ha_bridge_set(1);
    settle(); /* the sender thread: no remote has HomeAssistant devices yet */

    run_push();

    /* the device list */
    const frame_t *d0 = nth_type(1, RF_MSG_DEVICE_LIST_CHUNK, 0), *d1 = nth_type(1, RF_MSG_DEVICE_LIST_CHUNK, 1),
                  *d2 = nth_type(1, RF_MSG_DEVICE_LIST_CHUNK, 2);
    CHECK(count_type(1, RF_MSG_DEVICE_LIST_CHUNK) == 3 && d0 && d1 && d2 && d0->p[1] == 3 &&
          strcmp((const char *)&d0->p[3], "1") == 0 && strcmp((const char *)&d1->p[3], "4") == 0 &&
          strcmp((const char *)&d2->p[3], "2") == 0,
          "HA remote: the plain devices 1 and 4 first, then HomeAssistant device 2; 3 (not exported) not sent");
    CHECK(d2->p[2] == 16, "icon types: a HomeAssistant device of no icon gets its name's keyword (\"Lamp\")");
    d0 = nth_type(2, RF_MSG_DEVICE_LIST_CHUNK, 0);
    d1 = nth_type(2, RF_MSG_DEVICE_LIST_CHUNK, 1);
    CHECK(count_type(2, RF_MSG_DEVICE_LIST_CHUNK) == 2 && d0 && d1 && d0->p[1] == 2 &&
          strcmp((const char *)&d0->p[3], "1") == 0 && strcmp((const char *)&d1->p[3], "4") == 0,
          "older remote: only devices 1 and 4, at the same indexes");
    CHECK(count_type(2, RF_MSG_HA_DEVICE) == 0 && count_type(2, RF_MSG_HA_TEXT) == 0 && count_type(2, RF_MSG_HA_BRIDGE) == 0,
          "older remote: no RF_MSG_HA_* frame");
    const frame_t *a = nth_type(1, RF_MSG_ACT_DEVICES_CHUNK, 0);
    CHECK(a && a->p[2] == 3 && a->p[3] == 0 && a->p[4] == 2 && a->p[5] == 1,
          "HA remote: the activity's devices 1, 2, 4 as indexes 0, 2, 1");
    a = nth_type(2, RF_MSG_ACT_DEVICES_CHUNK, 0);
    CHECK(a && a->p[2] == 2 && a->p[3] == 0 && a->p[4] == 1, "older remote: the activity's devices as 0, 1");

    /* the icons of single commands (#741) go out for a HomeAssistant device's page too */
    const frame_t *ic = nth_type(1, RF_MSG_DEVICE_CMD_ICONS, 0);
    const frame_t *ic2 = nth_type(1, RF_MSG_DEVICE_CMD_ICONS, 1);
    CHECK(count_type(1, RF_MSG_DEVICE_CMD_ICONS) == 2 && ic && ic->p[0] == 0 && ic->p[1] == 0 && ic->p[2] == 1 &&
          (ic->p[3] | ic->p[4]) && ic2 && ic2->p[0] == 2 && ic2->p[1] == 0 && ic2->p[2] == 1 && (ic2->p[3] | ic2->p[4]) &&
          ic2->p[5] == 0 && count_type(2, RF_MSG_DEVICE_CMD_ICONS) == 1,
          "RF_MSG_DEVICE_CMD_ICONS: the plain device's command and the HomeAssistant device's");

    /* the HomeAssistant device */
    const frame_t *h = nth_type(1, RF_MSG_HA_DEVICE, 0);
    CHECK(count_type(1, RF_MSG_HA_DEVICE) == 1 && h && h->p[0] == 2 && h->p[1] == 0 && h->p[2] == 4,
          "RF_MSG_HA_DEVICE: device index 2, no flags, 4 commands");
    CHECK(h && h->p[3] == ((RF_HA_KIND_SLIDER << 4) | RF_HA_KIND_SWITCH) && h->p[4] == RF_HA_KIND_SELECT && h->p[5] == 0,
          "RF_MSG_HA_DEVICE: kinds switch, slider (byte 3), select, button (byte 4)");
    CHECK(h && h->p[15] == 0 && fields_of(h) == (RF_HA_FIELD_POWER | RF_HA_FIELD_LEVEL << 3 | RF_HA_FIELD_INPUT << 6),
          "RF_MSG_HA_DEVICE: from command 0, fields power, level, input, none");
    int labels_ok = 0;
    for (int i = 0; i < s_frame_count[1]; i++) {
        const frame_t *fr = &s_frames[1][i];
        if (fr->type != RF_MSG_DEVICE_CMD_CHUNK || fr->p[0] != 2) continue;
        const char *want[4] = { "Toggle", "Brightness", "Source", "Scene: evening reading" };
        if (fr->p[1] < 4 && strncmp((const char *)&fr->p[3], want[fr->p[1]], 22) == 0) labels_ok++;
    }
    CHECK(labels_ok == 4, "RF_MSG_DEVICE_CMD_CHUNK: the labels, cut to 22 bytes");
    char txt[512];
    CHECK(ha_text(1, RF_HA_TEXT_GROUP, 2, 0, 0, txt, sizeof(txt)) == 1 && strcmp(txt, "light") == 0, "RF_MSG_HA_TEXT: the group");
    CHECK(ha_text(1, RF_HA_TEXT_AREA, 2, 0, 0, txt, sizeof(txt)) == 1 && strcmp(txt, AREA) == 0, "RF_MSG_HA_TEXT: the area in UTF-8");
    CHECK(ha_text(1, RF_HA_TEXT_LABEL, 2, 3, 0, txt, sizeof(txt)) == 2 && strcmp(txt, LONG_LABEL) == 0,
          "RF_MSG_HA_TEXT: the label over 22 bytes, in two frames (offsets 0 and 20)");
    CHECK(count_text(1, RF_HA_TEXT_LABEL) == 2, "RF_MSG_HA_TEXT: no label that RF_MSG_DEVICE_CMD_CHUNK carries whole");
    CHECK(ha_text(1, RF_HA_TEXT_OPTION, 2, 2, 0, txt, sizeof(txt)) == 1 && strcmp(txt, "HDMI 1") == 0 &&
          ha_text(1, RF_HA_TEXT_OPTION, 2, 2, 1, txt, sizeof(txt)) == 2 && strcmp(txt, LONG_OPTION) == 0,
          "RF_MSG_HA_TEXT: the select's two options");
    int chunks = 0;
    for (int i = 0; i < s_frame_count[1]; i++) {
        uint8_t t = s_frames[1][i].type;
        chunks += t == RF_MSG_ACTIVITY_LIST_CHUNK || t == RF_MSG_ACT_PAGE || t == RF_MSG_ACT_APP ||
                  t == RF_MSG_DEVICE_LIST_CHUNK || t == RF_MSG_ACT_DEVICES_CHUNK || t == RF_MSG_BUTTON_ICON ||
                  t == RF_MSG_NAME_TAIL_CHUNK || t == RF_MSG_DEVICE_CMD_CHUNK || t == RF_MSG_DEVICE_CMD_ICONS ||
                  t == RF_MSG_BUTTON_LIST_CHUNK || t == RF_MSG_ACT_FLAGS || t == RF_MSG_TOUCH_KEY_BIND ||
                  t == RF_MSG_CONFIRM_KEY || t == RF_MSG_STEP_LIST_CHUNK || t == RF_MSG_HA_DEVICE || t == RF_MSG_HA_TEXT ||
                  t == RF_MSG_DEV_GROUP;
    }
    const frame_t *ce = nth_type(1, RF_MSG_CONFIG_END, 0);
    CHECK(ce && ce->p[0] == 0 && (ce->p[2] | (ce->p[3] << 8)) == chunks, "CONFIG_END clear: the count takes in RF_MSG_HA_DEVICE and RF_MSG_HA_TEXT");
    int last_end = -1, bridge_at = -1;
    for (int i = 0; i < s_frame_count[1]; i++) {
        if (s_frames[1][i].type == RF_MSG_CONFIG_END) last_end = i;
        if (s_frames[1][i].type == RF_MSG_HA_BRIDGE) bridge_at = i;
    }
    const frame_t *b = nth_type(1, RF_MSG_HA_BRIDGE, 0);
    CHECK(count_type(1, RF_MSG_HA_BRIDGE) == 1 && b && b->p[0] == 1 && bridge_at > last_end,
          "RF_MSG_HA_BRIDGE connected after CONFIG_END complete");
    CHECK(b && (b->p[3] | (b->p[4] << 8)) == 467 && (b->p[1] | (b->p[2] << 8)) == 0 &&
          (b->p[11] | (b->p[12] << 8)) == 0,
          "RF_MSG_HA_BRIDGE: the chosen icon's id for the lights, 0 for the others and an unknown file");

    /* RF_MSG_HA_VALUE */
    CHECK(value_frame("2", 1, RF_HA_KIND_SLIDER, 600, "Brightness") == RF_HA_VALUE_SENT && s_cmds == 1 &&
          strcmp(s_dev, "2") == 0 && strcmp(s_cmd, "Brightness") == 0 && strcmp(s_cmd_id, "c2") == 0 &&
          strcmp(s_value, "0.6") == 0, "HA value: slider 600 sends Brightness with 0.6");
    CHECK(value_frame("2", 1, RF_HA_KIND_SLIDER, 1000, "Brightness") == RF_HA_VALUE_SENT && strcmp(s_value, "1") == 0,
          "HA value: slider 1000 is 1");
    CHECK(value_frame("2", 1, RF_HA_KIND_SLIDER, 1001, "Brightness") == RF_HA_VALUE_OUT_OF_RANGE && s_cmds == 0,
          "HA value: slider 1001 is out of range, nothing sent");
    CHECK(value_frame("2", 2, RF_HA_KIND_SELECT, 1, "Source") == RF_HA_VALUE_SENT && strcmp(s_cmd, "Input") == 0 &&
          strcmp(s_value, "\"" LONG_OPTION "\"") == 0, "HA value: select index 1 sends its option as a JSON string");
    CHECK(value_frame("2", 2, RF_HA_KIND_SELECT, 2, "Source") == RF_HA_VALUE_OUT_OF_RANGE && s_cmds == 0,
          "HA value: select index 2 (two options) is out of range");
    CHECK(value_frame("2", 1, RF_HA_KIND_SELECT, 0, "Brightness") == RF_HA_VALUE_NO_COMMAND && s_cmds == 0,
          "HA value: a select value for a slider: no such command");
    CHECK(value_frame("2", 0, RF_HA_KIND_SLIDER, 5, "Toggle") == RF_HA_VALUE_NO_COMMAND && s_cmds == 0,
          "HA value: a slider value for a switch: no such command");
    CHECK(value_frame("2", 3, RF_HA_KIND_SLIDER, 5, "Brightness") == RF_HA_VALUE_NO_COMMAND && s_cmds == 0,
          "HA value: another label at the index: refused, no other command is looked for");
    CHECK(value_frame("2", 1, RF_HA_KIND_SLIDER, 5, "Volume") == RF_HA_VALUE_NO_COMMAND && s_cmds == 0 &&
          value_frame("2", 2, RF_HA_KIND_SELECT, 0, "Sound mode") == RF_HA_VALUE_NO_COMMAND && s_cmds == 0,
          "HA value: a slider's and a select's own index with another label: refused");
    CHECK(value_frame("1", 0, RF_HA_KIND_SLIDER, 5, "Play") == RF_HA_VALUE_NO_COMMAND && s_cmds == 0,
          "HA value: a plain device: no such command");
    CHECK(value_frame("3", 1, RF_HA_KIND_SLIDER, 5, "Brightness") == RF_HA_VALUE_NO_COMMAND && s_cmds == 0,
          "HA value: a device no longer exported: no such command");
    CHECK(value_frame("2", 1, 1, 5, "Brightness") == RF_HA_VALUE_NO_COMMAND && s_cmds == 0,
          "HA value: kind 1 (switch) is refused");
    rf_ha_bridge_set(0);
    CHECK(value_frame("2", 1, RF_HA_KIND_SLIDER, 600, "Brightness") == RF_HA_VALUE_NO_BRIDGE && s_cmds == 0,
          "HA value: the bridge away, nothing sent");
    settle(); /* the sender thread tries RF_MSG_HA_BRIDGE 0 to slot 1: no radio, no ACK */
    rf_ha_bridge_set(1);
    settle();

    /* hub_rf restarted after the bridge's last event (no push since): the state is not known.
       A value is refused once, and that refusal reads the state from hub_daemon for the next. */
    rf_ha_reset();
    s_daemon_bridge = 1;
    s_bridge_reads = 0;
    CHECK(value_frame("2", 1, RF_HA_KIND_SLIDER, 500, "Brightness") == RF_HA_VALUE_NO_BRIDGE && s_cmds == 0,
          "HA value: the bridge's state not known yet: refused");
    settle();
    CHECK(rf_ha_bridge_state() == 1 && s_bridge_reads >= 1, "HA value: the refusal read the state from hub_daemon");
    settle(); /* the sender tells slot 1 (it has HomeAssistant devices): no radio, no ACK */
    CHECK(value_frame("2", 1, RF_HA_KIND_SLIDER, 500, "Brightness") == RF_HA_VALUE_SENT && strcmp(s_value, "0.5") == 0,
          "HA value: then sent");
    /* hub_rf start (rf_main.c) */
    rf_ha_reset();
    s_bridge_reads = 0;
    rf_ha_start();
    settle();
    CHECK(rf_ha_bridge_state() == 1 && s_bridge_reads == 1, "start: reads the bridge's state once");
    s_daemon_bridge = -1;
    rf_ha_bridge_set(1);
    settle();

    /* an entry of the device's screen_buttons on slot 1 */
    write_file("/data/harmony/remote_slot1_map.json",
               "{\"activities\": {}, \"devices\": {\"2\": {\"screen_buttons\": ["
               "{\"label\": \"Dim\", \"deviceId\": \"2\", \"command\": \"Brightness\"},"
               "{\"label\": \"TV play\", \"deviceId\": \"1\", \"command\": \"Play\"},"
               "{\"label\": \"Half\", \"deviceId\": \"2\", \"command\": \"Brightness\", \"value\": 0.5,"
               " \"confirm\": true, \"icon\": \"bulb_on.png\", \"iconOnly\": true},"
               "{\"label\": \"Up\", \"deviceId\": \"2\", \"command\": \"Brightness\", \"by\": 5}]}}}");
    rf_keymap_invalidate_map(1);
    CHECK(value_frame("2", 1, RF_HA_KIND_SLIDER, 600, "Brightness") == RF_HA_VALUE_NO_COMMAND && s_cmds == 0,
          "HA value: the page changed since the push: refused");
    run_push();
    h = nth_type(1, RF_MSG_HA_DEVICE, 0);
    CHECK(h && h->p[1] == RF_HA_DEV_OWN_ORDER, "screen_buttons: the page keeps the order chosen on the Hub");
    CHECK(h && h->p[2] == 4 && h->p[3] == RF_HA_KIND_SLIDER && h->p[4] == RF_HA_KIND_BUTTON &&
          fields_of(h) == RF_HA_FIELD_LEVEL,
          "screen_buttons: Dim is a slider with its level, another device's entry and one with a fixed value or a by 0");
    /* the last run of icons and flags is the HomeAssistant page's: entry 1 has its command's icon,
     * entry 2 its own with both flags */
    const frame_t *own = nth_type(1, RF_MSG_DEVICE_CMD_ICONS, count_type(1, RF_MSG_DEVICE_CMD_ICONS) - 1);
    CHECK(own && h && own->at > h->at && own->p[0] == h->p[0] && own->p[1] == 1 && own->p[2] == 2 &&
          (own->p[3] | own->p[4]) != 0 && own->p[5] == 0 && (own->p[6] | own->p[7]) != 0 &&
          own->p[8] == (RF_BTN_FLAG_ICON_ONLY | RF_BTN_FLAG_CONFIRM),
          "screen_buttons: a HomeAssistant page's icons, Icon only and Confirm go out too");
    CHECK(count_text(1, RF_HA_TEXT_OPTION) == 0 && count_text(1, RF_HA_TEXT_LABEL) == 0, "screen_buttons: no option or label text");
    CHECK(value_frame("2", 0, RF_HA_KIND_SLIDER, 250, "Dim") == RF_HA_VALUE_SENT && strcmp(s_cmd, "Brightness") == 0 &&
          strcmp(s_value, "0.25") == 0, "screen_buttons: Dim sends Brightness 0.25");
    CHECK(value_frame("2", 1, RF_HA_KIND_SLIDER, 250, "TV play") == RF_HA_VALUE_NO_COMMAND && s_cmds == 0,
          "screen_buttons: an entry of another device: no such command");

    /* a restart of hub_rf: the checksums come back from the version file */
    memset(g_rf_ha_pages, 0, sizeof(g_rf_ha_pages));
    CHECK(value_frame("2", 0, RF_HA_KIND_SLIDER, 250, "Dim") == RF_HA_VALUE_NO_COMMAND, "page: no checksum kept: refused");
    rf_state_load_version_file(1);
    CHECK(value_frame("2", 0, RF_HA_KIND_SLIDER, 250, "Dim") == RF_HA_VALUE_SENT, "page: the checksum survives a restart");
    /* an id from an edited import that would break the file's JSON: left out, the rest is kept */
    {
        rf_ha_pages_t *k = &g_rf_ha_pages[0];
        rf_ha_pages_t kept = *k;
        k->page[k->n] = k->page[0];
        snprintf(k->page[0].id, sizeof(k->page[0].id), "a\"b");
        snprintf(k->page[k->n + 1].id, sizeof(k->page[0].id), "c\\");
        k->n += 2;
        rf_state_save_version_file(1);
        uint32_t caps = g_remote_versions[0].caps;
        g_remote_versions[0].caps = 0;
        memset(g_rf_ha_pages, 0, sizeof(g_rf_ha_pages));
        rf_state_load_version_file(1);
        CHECK(g_remote_versions[0].caps == caps && k->n == kept.n &&
              value_frame("2", 0, RF_HA_KIND_SLIDER, 250, "Dim") == RF_HA_VALUE_SENT,
              "page: a device id with a quote or a backslash does not spoil the version file");
        *k = kept;
        rf_state_save_version_file(1);
    }
    uint8_t cv = g_remote_versions[0].config_version;
    g_remote_versions[0].config_version = (uint8_t)(cv + 1);
    CHECK(value_frame("2", 0, RF_HA_KIND_SLIDER, 250, "Dim") == RF_HA_VALUE_NO_COMMAND,
          "page: the remote reports another config version: refused");
    g_remote_versions[0].config_version = cv;

    /* 30 commands, one of them kept without its export; a device with an empty page; deviceOrder */
    {
        char *d = malloc(16384);
        strcpy(d, "{\"devices\": [{\"id\": \"1\", \"name\": \"TV\", \"commands\": [\"Play\"]},"
                  "{\"id\": \"5\", \"name\": \"Box\", \"type\": \"HomeAssistant\", \"group\": \"media_player\","
                  " \"ha\": {\"key\": \"k5\"}, \"commands\": [");
        for (int i = 0; i < 30; i++) {
            const char *more = i == 1 ? ", \"ha\": {\"exported\": false}, \"kind\": \"slider\"" :
                               i == 2 ? ", \"kind\": \"button\", \"stateField\": \"muted\"" :
                               i == 25 ? ", \"kind\": \"slider\", \"stateField\": \"volume\"" :
                               i == 27 ? ", \"kind\": \"slider\", \"stateField\": \"color_temp\"" :
                               i == 28 ? ", \"kind\": \"slider\", \"stateField\": \"hue\"" :
                               i == 29 ? ", \"kind\": \"button\", \"stateField\": \"hue\"" :
                               i == 26 ? ", \"kind\": \"select\", \"stateField\": \"level\", \"options\": [\"a\"]" : "";
            sprintf(d + strlen(d), "%s{\"name\": \"C%d\", \"label\": \"C%d\"%s}", i ? "," : "", i, i, more);
        }
        sprintf(d + strlen(d), "]}, %s]}", ha_dev("6", "true"));
        write_file("/data/harmony/config/devices.json", d);
        free(d);
        write_file("/data/harmony/remote_slot1_map.json",
                   "{\"activities\": {}, \"deviceOrder\": [\"6\", \"1\", \"5\"], \"devices\": {\"6\": {\"screen_buttons\": []}}}");
        run_push();
        const frame_t *l0 = nth_type(1, RF_MSG_DEVICE_LIST_CHUNK, 0), *l2 = nth_type(1, RF_MSG_DEVICE_LIST_CHUNK, 2);
        CHECK(l0 && l2 && strcmp((const char *)&l0->p[3], "6") == 0 && strcmp((const char *)&l2->p[3], "5") == 0,
              "deviceOrder arranges the HomeAssistant devices too");
        const frame_t *e = nth_type(1, RF_MSG_HA_DEVICE, 0), *f1 = nth_type(1, RF_MSG_HA_DEVICE, 1),
                      *f2 = nth_type(1, RF_MSG_HA_DEVICE, 2);
        CHECK(count_type(1, RF_MSG_HA_DEVICE) == 3 && e && e->p[0] == 0 && e->p[2] == 0 &&
              ha_text(1, RF_HA_TEXT_GROUP, 0, 0, 0, txt, sizeof(txt)) == 1,
              "an empty page: one RF_MSG_HA_DEVICE with no kinds, the group still follows");
        CHECK(e && f1 && f2 && e->p[1] == RF_HA_DEV_OWN_ORDER && f1->p[1] == 0 && f2->p[1] == 0,
              "the order flag is the device's own: set on the empty list, not on the page without one");
        CHECK(f1 && f2 && f1->p[0] == 2 && f1->p[2] == 24 && f1->p[15] == 0 && f2->p[0] == 2 && f2->p[2] == 6 &&
              f2->p[15] == 24, "30 commands: two RF_MSG_HA_DEVICE, 24 from 0 and 6 from 24");
        CHECK(f1 && kind_at(f1, 1) == RF_HA_KIND_NOT_SENDABLE && kind_at(f1, 2) == RF_HA_KIND_BUTTON &&
              fields_of(f1) == RF_HA_FIELD_MUTED << 6, "a command that is not exported is 0xF with no field; a mute button's field");
        CHECK(f2 && kind_at(f2, 1) == RF_HA_KIND_SLIDER && kind_at(f2, 2) == RF_HA_KIND_SELECT &&
              fields_of(f2) == (RF_HA_FIELD_VOLUME << 3 | RF_HA_FIELD_COLOR_TEMP << 9 | RF_HA_FIELD_HUE << 12),
              "the fields of a volume, a white and a colour slider; a select that is not the input and a hue button have none");
        CHECK(value_frame("5", 25, RF_HA_KIND_SLIDER, 300, "C25") == RF_HA_VALUE_SENT && strcmp(s_value, "0.3") == 0 &&
              value_frame("5", 1, RF_HA_KIND_SLIDER, 300, "C1") == RF_HA_VALUE_NO_COMMAND,
              "HA value: command 25 is sent, the one not exported refused");

        /* a list of 30: the order flag is in both frames */
        char *m = malloc(8192);
        strcpy(m, "{\"activities\": {}, \"devices\": {\"5\": {\"screen_buttons\": [");
        for (int i = 0; i < 30; i++)
            sprintf(m + strlen(m), "%s{\"label\": \"C%d\", \"command\": \"C%d\"}", i ? "," : "", 29 - i, 29 - i);
        strcat(m, "]}}}");
        write_file("/data/harmony/remote_slot1_map.json", m);
        free(m);
        run_push();
        int own_order = 0;
        for (int i = 0; i < count_type(1, RF_MSG_HA_DEVICE); i++) {
            const frame_t *fr = nth_type(1, RF_MSG_HA_DEVICE, i);
            if (fr->p[1] == RF_HA_DEV_OWN_ORDER && (fr->p[15] == 0 ? fr->p[2] == 24 : fr->p[15] == 24 && fr->p[2] == 6)) own_order++;
        }
        CHECK(count_type(1, RF_MSG_HA_DEVICE) == 3 && own_order == 2, "a list of 30: the order flag in both of its frames");
    }

    /* the 255 frame budget: 24 HomeAssistant devices, 4 commands with a 61-byte label (4 frames
     * each: 384 label frames), so the labels go and the areas stay; then 200-byte areas (10
     * frames each: 240 + 24 groups + 48 options), so the areas go too; then 16
     * options of 25 bytes (32 frames a select), so only the first 7 selects keep theirs */
    for (int round = 0; round < 3; round++) {
        char *big = malloc(262144);
        strcpy(big, "{\"devices\": [");
        for (int d = 0; d < 24; d++) {
            char one[4096];
            char area[256];
            char opts[1024] = "\"x\", \"y\"";
            for (int o = 0; round == 2 && o < 16; o++)
                sprintf(o ? opts + strlen(opts) : opts, "%s\"Option number %02d of sixteen\"", o ? ", " : "", o);
            if (round != 1) snprintf(area, sizeof(area), "Room %d", d);
            else {
                memset(area, 'a', 200);
                area[200] = '\0';
            }
            snprintf(one, sizeof(one),
                     "%s{\"id\": \"%d\", \"name\": \"HA %d\", \"type\": \"HomeAssistant\", \"group\": \"light\", \"area\": \"%s\","
                     " \"ha\": {\"key\": \"h%d\"}, \"commands\": ["
                     "{\"name\": \"A\", \"label\": \"A very long label for a Home Assistant command, sixty-one b\", \"kind\": \"button\"},"
                     "{\"name\": \"B\", \"label\": \"B very long label for a Home Assistant command, sixty-one b\", \"kind\": \"button\"},"
                     "{\"name\": \"C\", \"label\": \"C very long label for a Home Assistant command, sixty-one b\", \"kind\": \"button\"},"
                     "{\"name\": \"D\", \"label\": \"D very long label\", \"kind\": \"select\", \"options\": [%s]}]}",
                     d ? "," : "", 10 + d, d, area, d, opts);
            strcat(big, one);
        }
        strcat(big, "]}");
        write_file("/data/harmony/config/devices.json", big);
        free(big);
        write_file("/data/harmony/remote_slot1_map.json", "{\"activities\": {}}");
        run_push();
        int texts = count_type(1, RF_MSG_HA_TEXT);
        char msg[160];
        if (round == 0) {
            snprintf(msg, sizeof(msg), "budget: labels left out, 24 areas and groups and 48 options kept (%d frames)", texts);
            CHECK(count_type(1, RF_MSG_HA_DEVICE) == 24 && count_text(1, RF_HA_TEXT_LABEL) == 0 &&
                  count_text(1, RF_HA_TEXT_AREA) == 24 && count_text(1, RF_HA_TEXT_GROUP) == 24 &&
                  count_text(1, RF_HA_TEXT_OPTION) == 48 && texts <= RF_HA_TEXT_FRAMES_MAX, msg);
            const frame_t *hd = nth_type(1, RF_MSG_DEVICE_LIST_CHUNK, 0);
            CHECK(hd && hd->p[2] == 0,
                  "icon types: a HomeAssistant device of no icon and no keyword (\"HA 0\") gets none, not the TV");
        } else if (round == 2) {
            int whole = 0, cut = 0;
            for (int i = 0; i < 24; i++) {
                const frame_t *hd = nth_type(1, RF_MSG_HA_DEVICE, i);
                if (hd && kind_at(hd, 3) == RF_HA_KIND_SELECT && i < 7) whole++;
                if (hd && kind_at(hd, 3) == RF_HA_KIND_NOT_SENDABLE && i >= 7) cut++;
            }
            snprintf(msg, sizeof(msg), "budget: the first 7 selects keep their options, the others are 0xF (%d frames)", texts);
            CHECK(whole == 7 && cut == 17 && count_text(1, RF_HA_TEXT_OPTION) == 7 * 32 &&
                  count_text(1, RF_HA_TEXT_GROUP) == 24 && count_text(1, RF_HA_TEXT_AREA) == 0, msg);
        } else {
            snprintf(msg, sizeof(msg), "budget: labels and areas left out, groups and options kept (%d frames)", texts);
            CHECK(count_text(1, RF_HA_TEXT_LABEL) == 0 && count_text(1, RF_HA_TEXT_AREA) == 0 &&
                  count_text(1, RF_HA_TEXT_GROUP) == 24 && count_text(1, RF_HA_TEXT_OPTION) == 48 &&
                  texts <= RF_HA_TEXT_FRAMES_MAX, msg);
        }
    }

    /* a HomeAssistant device without ha.key (12.3) is a plain one: the icon type of any other */
    write_file("/data/harmony/config/devices.json",
               "{\"devices\": [{\"id\": \"1\", \"name\": \"HA 0\", \"type\": \"HomeAssistant\", \"commands\": [\"On\"]}]}");
    run_push();
    const frame_t *kl1 = nth_type(1, RF_MSG_DEVICE_LIST_CHUNK, 0), *kl2 = nth_type(2, RF_MSG_DEVICE_LIST_CHUNK, 0);
    CHECK(kl1 && kl2 && kl1->p[2] == 1 && kl2->p[2] == 1,
          "icon types: a HomeAssistant device without ha.key gets the TV default, on every remote");

    /* RF_CAP_HA_DEVICES from VERSION_REPORT payload[7], kept in the version file */
    rf_frame_t vr;
    uint8_t vp[25] = {0};
    vp[0] = 4; vp[1] = 1; vp[2] = 0; vp[3] = g_config_version;
    vp[4] = (uint8_t)(base & 0xFF);
    vp[5] = (uint8_t)((base >> 8) & 0xFF);
    vp[6] = 7;                                        /* the C library byte: not a capability */
    vp[7] = (uint8_t)(RF_CAP_HA_DEVICES >> 16);
    rf_build_frame(&vr, 2, RF_MSG_VERSION_REPORT, 1, 0, vp, 8);
    handle_rf_frame(&vr);
    CHECK(g_remote_versions[1].caps == (base | RF_CAP_HA_DEVICES) && g_remote_versions[1].libc == 7,
          "VERSION_REPORT: payload[7] gives the third capability byte, payload[6] stays the C library");
    rf_state_save_version_file(2);
    g_remote_versions[1].caps = 0;
    rf_state_load_version_file(2);
    CHECK(g_remote_versions[1].caps == (base | RF_CAP_HA_DEVICES), "RF_CAP_HA_DEVICES survives a Hub RF restart");
    settle();

    /* GET /api/rf/status: a sync pending for HomeAssistant devices only (config_store.c
     * notify_rf_push_config_ha(), "ha_only") shows only while a remote takes them */
    static char status[16384];
    write_file("/data/harmony/rf_sync_pending.flag", "1\n");
    write_file("/data/harmony/rf_sync_pending_details.json",
               "{\"slot\":0,\"ha_only\":true,\"diff\":\"Home Assistant devices updated.\"}\n");
    g_remote_versions[0].caps = base;
    g_remote_versions[1].caps = base;
    CHECK(rf_sync_pending_ha_only(), "ha_only read from the details");
    CHECK(rf_build_status_json(status, sizeof(status), 0) > 0 && strstr(status, "\"sync_pending\":false"),
          "status: an HA-only change, no remote takes HomeAssistant devices: no sync pending");
    g_remote_versions[1].caps = base | RF_CAP_HA_DEVICES;
    CHECK(rf_build_status_json(status, sizeof(status), 0) > 0 && strstr(status, "\"sync_pending\":true"),
          "status: an HA-only change and slot 2 takes HomeAssistant devices: sync pending");
    g_paired_remotes[1].active = false;
    CHECK(rf_build_status_json(status, sizeof(status), 0) > 0 && strstr(status, "\"sync_pending\":false"),
          "status: ... not while that remote is not active");
    g_paired_remotes[1].active = true;
    g_remote_versions[1].caps = base;
    write_file("/data/harmony/rf_sync_pending_details.json",
               "{\"slot\":0,\"diff\":\"Devices and activities updated.\"}\n");
    CHECK(!rf_sync_pending_ha_only() && rf_build_status_json(status, sizeof(status), 0) > 0 &&
          strstr(status, "\"sync_pending\":true"), "status: any other change: sync pending for every remote");

    /* RF_MSG_HA_STATE: the devices' states, to the remotes with HomeAssistant devices */
    write_file("/data/harmony/config/devices.json", devs);
    write_file("/data/harmony/remote_slot1_map.json", "{\"activities\": {}}");
    g_remote_versions[0].caps = base | RF_CAP_HA_DEVICES;
    run_push(); /* slot 1 holds device 2 */
    {
        int sv[2];
        if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sv) != 0) { perror("socketpair"); exit(1); }
        memset(s_frame_count, 0, sizeof(s_frame_count));
        s_stop = 0;
        g_rf_fd = sv[0];
        s_radio_fd = sv[1];
        pthread_t th;
        test_thread(&th, NULL, radio_worker, NULL);

        /* hub_daemon does not answer yet: no frame at all, then all of them after the next read */
        rf_ha_reset();
        s_daemon_bridge = 1;
        s_daemon_states = NULL;
        rf_ha_start();
        settle();
        usleep(60000); /* rf_ha_set_read_retry_ms(50): the next tick reads again */
        CHECK(s_frame_count[1] == 0, "HA state: nothing goes before everything is read");
        s_daemon_states = "{\"ok\":true,\"devices\":["
            "{\"device\":\"2\",\"source\":\"ha\",\"available\":true,\"power\":\"on\",\"level\":0.071,\"volume\":0.25,"
            "\"muted\":true,\"input\":\"" LONG_OPTION "\"},"
            "{\"device\":\"5\",\"source\":\"bt_link\",\"available\":true,\"power\":\"on\",\"level\":null},"
            "{\"device\":\"3\",\"source\":\"ha\",\"available\":true,\"power\":\"off\",\"level\":null}]}";
        s_state_reads = 0;
        rf_ha_tick();
        wait_frames(RF_MSG_HA_STATE, 2);
        const frame_t *a = nth_type(1, RF_MSG_HA_STATE, 0), *b = nth_type(1, RF_MSG_HA_STATE, 1);
        CHECK(s_frames[1][0].type == RF_MSG_HA_BRIDGE && count_type(1, RF_MSG_HA_BRIDGE) == 1, "HA state: the bridge's frame first");
        CHECK(s_state_reads == 1 && count_type(1, RF_MSG_HA_STATE) == 2 && count_type(2, RF_MSG_HA_STATE) == 0,
              "HA state: read once from hub_daemon, the two ha devices to slot 1 only (bt_link left out)");
        CHECK(a && memcmp(a->p, "2\0\0\0", 4) == 0 && a->p[4] == 1 && a->p[5] == 1 && u16(&a->p[6]) == 71 &&
              u16(&a->p[8]) == 250 && a->p[10] == 1 && a->p[11] == 1,
              "HA state: device 2 available, on, level 71, volume 250, muted, input the second option");
        CHECK(b && memcmp(b->p, "3\0\0\0", 4) == 0 && b->p[5] == 0 && u16(&b->p[6]) == RF_HA_LEVEL_NONE &&
              u16(&b->p[8]) == RF_HA_LEVEL_NONE && b->p[10] == RF_HA_STATE_UNKNOWN && b->p[11] == RF_HA_INPUT_NONE,
              "HA state: device 3 off, nothing else known");
#define ST2(level, input) "{\"device\":\"2\",\"available\":true,\"power\":\"on\",\"level\":" level ",\"input\":\"" input "\"}"
        CHECK(post_states("[" ST2("0.5", "HDMI 1") ",{\"device\":\"3\",\"available\":true,\"power\":\"off\"}]") == 1,
              "HA state: a post with one change counts one");
        wait_frames(RF_MSG_HA_STATE, 3);
        settle();
        const frame_t *c = nth_type(1, RF_MSG_HA_STATE, 2);
        CHECK(count_type(1, RF_MSG_HA_STATE) == 3 && c && c->p[0] == '2' && u16(&c->p[6]) == 500 && c->p[11] == 0,
              "HA state: only the changed device goes again");
        rf_ha_slot_started(1, 1);
        wait_frames(RF_MSG_HA_STATE, 5);
        CHECK(count_type(1, RF_MSG_HA_STATE) == 5 && s_state_reads == 1,
              "HA state: remote_ui restarted: both states again, not read again");
        CHECK(rf_ha_states_set(NULL, NULL) == -1, "HA state: a post without a list is refused");
        rf_ha_after_push(1, NULL, 0); /* the push above carried device 2 only */
        const frame_t *d = nth_type(1, RF_MSG_HA_STATE, 5);
        CHECK(count_type(1, RF_MSG_HA_STATE) == 6 && d && d->p[0] == '2',
              "HA state: after a push, the state of the device it carried only");
        CHECK(post_states("[" ST2("0.5", "HDMI 1") ",{\"device\":\"3\",\"available\":true,\"power\":\"on\"}]") == 1,
              "HA state: a device the remote has not got changes");
        settle();
        CHECK(count_type(1, RF_MSG_HA_STATE) == 6, "HA state: ... and is not sent to it");

        /* no ACK for the first try, a newer state meanwhile: the next try carries that one */
        settle();
        s_asleep = s_hold_retry = 1;
        post_states("[" ST2("0.6", "HDMI 1") "]");
        wait_frames(RF_MSG_HA_STATE, 7);
        post_states("[" ST2("0.7", "HDMI 1") "]");
        s_asleep = s_hold_retry = 0;
        wait_frames(RF_MSG_HA_STATE, 8);
        settle();
        const frame_t *o = nth_type(1, RF_MSG_HA_STATE, 6), *n = nth_type(1, RF_MSG_HA_STATE, 7);
        CHECK(count_type(1, RF_MSG_HA_STATE) == 8 && o && n && u16(&o->p[6]) == 600 && u16(&n->p[6]) == 700 && o->seq != n->seq,
              "HA state: a newer state replaces the one not ACKed, under a new sequence number");

        /* asleep for all tries: what it missed goes when it is heard */
        s_asleep = 1;
        post_states("[" ST2("0.8", "HDMI 1") "]");
        wait_frames(RF_MSG_HA_STATE, 11);
        settle();
        CHECK(count_type(1, RF_MSG_HA_STATE) == 11, "HA state: three tries, then no more");
        s_asleep = 0;
        rf_ha_heard(1);
        wait_frames(RF_MSG_HA_STATE, 12);
        const frame_t *m = nth_type(1, RF_MSG_HA_STATE, 11);
        CHECK(m && u16(&m->p[6]) == 800, "HA state: the remote is heard: it gets the state it missed");
        rf_ha_heard(1);
        settle();
        CHECK(count_type(1, RF_MSG_HA_STATE) == 12, "HA state: ... once");

        /* a remote update runs: held back, then sent */
        int was = g_rf_ota.status_code;
        g_rf_ota.status_code = 3;
        post_states("[" ST2("0.9", "HDMI 1") "]");
        rf_ha_tick();
        settle();
        CHECK(count_type(1, RF_MSG_HA_STATE) == 12, "HA state: nothing during a remote update");
        g_rf_ota.status_code = was;
        rf_ha_tick();
        CHECK(wait_frames(RF_MSG_HA_STATE, 13) && u16(&nth_type(1, RF_MSG_HA_STATE, 12)->p[6]) == 900, "HA state: ... then the latest");

        /* the IR tables' transfer, a remote plugin's and a config push hold back the state and the bridge too */
        for (int push = 0; push < 2; push++) {
            int before = count_type(1, RF_MSG_HA_BRIDGE), had = count_type(1, RF_MSG_HA_STATE);
            if (push) g_config_push_running = true;
            else {
                s_blob_transfer = 1;
                post_states("[" ST2("0.8", "HDMI 1") "]");
                rf_ha_bridge_set(0);
                settle();
                rf_ha_bridge_set(1);
                rf_ha_tick();
                settle();
                CHECK(count_type(1, RF_MSG_HA_STATE) == had && count_type(1, RF_MSG_HA_BRIDGE) == before,
                      "HA state: nothing during a blob transfer (the IR tables)");
                s_plugin_transfer = 1; /* the next one starts at once */
                s_blob_transfer = 0;
            }
            post_states("[" ST2("0.7", "HDMI 1") "]");
            post_states(push ? "[" ST2("0.65", "HDMI 1") "]" : "[" ST2("0.6", "HDMI 1") "]");
            rf_ha_bridge_set(0);
            settle();
            rf_ha_bridge_set(1);
            rf_ha_tick();
            settle();
            CHECK(count_type(1, RF_MSG_HA_STATE) == had && count_type(1, RF_MSG_HA_BRIDGE) == before,
                  push ? "HA state: nothing during a config push" : "HA state: nothing during a remote plugin's transfer");
            g_config_push_running = false;
            s_plugin_transfer = 0;
            rf_ha_tick();
            CHECK(wait_frames(RF_MSG_HA_STATE, had + 1) && u16(&nth_type(1, RF_MSG_HA_STATE, had)->p[6]) == (push ? 650 : 600),
                  "HA state: ... then the latest");
            settle();
        }

        /* remote_ui starts again before the ACK of a state is taken: that ACK says nothing about it */
        s_restart_before_ack = 1;
        post_states("[" ST2("0.55", "HDMI 1") "]");
        CHECK(wait_frames(RF_MSG_HA_STATE, 17) && u16(&nth_type(1, RF_MSG_HA_STATE, 16)->p[6]) == 550,
              "HA state: the remote started again before the ACK: the state goes again");
        settle();

        /* the remote reports another config version: a push follows, nothing goes before its end */
        int bridges = count_type(1, RF_MSG_HA_BRIDGE);
        rf_ha_slot_started(1, 0);
        post_states("[" ST2("0.1", "HDMI 1") "]");
        rf_ha_tick();
        settle();
        CHECK(count_type(1, RF_MSG_HA_STATE) == 17 && count_type(1, RF_MSG_HA_BRIDGE) == bridges,
              "HA state: another config version: nothing until the push");
        rf_ha_after_push(1, NULL, 0);
        CHECK(count_type(1, RF_MSG_HA_STATE) == 18 && count_type(1, RF_MSG_HA_BRIDGE) == bridges + 1,
              "HA state: ... both at its end");

        /* the page changes on the Hub: the input has no index until the next push */
        char *changed = malloc(sizeof(devs) + 8);
        strcpy(changed, devs);
        char *at = strstr(changed, "HDMI 1");
        memcpy(at, "HDMI 9", 6);
        strcat(strcpy(changed + strlen(changed) - 1, " "), "}"); /* another size too */
        write_file("/data/harmony/config/devices.json", changed);
        free(changed);
        rf_ha_tick();
        wait_frames(RF_MSG_HA_STATE, 19);
        const frame_t *g = nth_type(1, RF_MSG_HA_STATE, 18);
        CHECK(g && g->p[11] == RF_HA_INPUT_NONE && u16(&g->p[6]) == 100,
              "HA state: the page changed since the push: no input index, the level as usual");
        CHECK(value_frame("2", 1, RF_HA_KIND_SLIDER, 600, "Brightness") == RF_HA_VALUE_NO_COMMAND,
              "HA value: ... and a value for the device is refused");

        /* a change whose ACK is lost, then back to what the remote ACKed before: it goes again */
        settle();
        s_asleep = s_hold_retry = 1;
        post_states("[" ST2("0.2", "HDMI 1") "]");
        wait_frames(RF_MSG_HA_STATE, 20);
        post_states("[" ST2("0.1", "HDMI 1") "]");
        s_asleep = s_hold_retry = 0;
        wait_frames(RF_MSG_HA_STATE, 21);
        settle();
        g = nth_type(1, RF_MSG_HA_STATE, 20);
        CHECK(count_type(1, RF_MSG_HA_STATE) == 21 && g && u16(&g->p[6]) == 100,
              "HA state: back to the last ACKed state after a lost ACK: sent, the remote may show the other");
        bridges = count_type(1, RF_MSG_HA_BRIDGE);
        s_asleep = s_hold_retry = 1;
        rf_ha_bridge_set(0);
        wait_frames(RF_MSG_HA_BRIDGE, bridges + 1);
        rf_ha_bridge_set(1);
        s_asleep = s_hold_retry = 0;
        wait_frames(RF_MSG_HA_BRIDGE, bridges + 2);
        settle();
        const frame_t *br = nth_type(1, RF_MSG_HA_BRIDGE, count_type(1, RF_MSG_HA_BRIDGE) - 1);
        CHECK(count_type(1, RF_MSG_HA_BRIDGE) >= bridges + 2 && br && br->p[0] == 1, "HA bridge: ... the same for the bridge");

        /* a push that failed, or a version report that was lost: all again once it is heard */
        int states = count_type(1, RF_MSG_HA_STATE);
        bridges = count_type(1, RF_MSG_HA_BRIDGE);
        rf_ha_states_lost(1);
        settle();
        CHECK(count_type(1, RF_MSG_HA_STATE) == states, "HA state: a failed push: nothing at once");
        rf_ha_heard(1);
        CHECK(wait_frames(RF_MSG_HA_STATE, states + 1) && count_type(1, RF_MSG_HA_BRIDGE) == bridges + 1,
              "HA state: ... the bridge and the states when it is heard");
        rf_frame_t unit = { .dev_slot = 1, .msg_type = RF_MSG_UNIT_ID };
        g_remote_versions[0].last_report_ms = get_monotonic_ms();
        handle_rf_frame(&unit);
        settle();
        CHECK(count_type(1, RF_MSG_HA_STATE) == states + 1, "HA state: a unit id after its version report: nothing more");
        g_remote_versions[0].last_report_ms = get_monotonic_ms() - 60000;
        handle_rf_frame(&unit);
        CHECK(wait_frames(RF_MSG_HA_STATE, states + 2), "HA state: a unit id whose version report was lost: the states again");
        settle();

        /* a custom image for the lights: sent until it arrives, also after a restart of hub_rf */
        mkdir("/data/harmony/custom_icons", 0755);
        write_file("/data/harmony/custom_icons/mylamp.png", "png");
        write_file("/data/harmony/config/ha_icons.json", "{\"ha_light\": \"mylamp\"}");
        s_icon_result = -1;
        s_icon_syncs = 0;
        rf_ha_icons_changed();
        settle();
        CHECK(s_icon_syncs == 1, "HA icons: a custom image goes to the remote");
        s_icon_result = 0;
        s_icon_syncs = 0;
        rf_ha_start();
        settle();
        rf_ha_heard(1);
        settle();
        CHECK(s_icon_syncs == 1, "HA icons: hub_rf starts: the image goes again, once it arrived no more");

        /* chosen while the remote sleeps: rounds it cannot answer do not count, other changes start
         * none, and the image goes once it answers or is heard */
        s_icon_result = -1;
        s_asleep = 1;
        s_icon_syncs = 0;
        rf_ha_icons_changed();
        settle();
        for (int i = 0; i < 4; i++) {
            post_states(i % 2 ? "[" ST2("0.3", "HDMI 1") "]" : "[" ST2("0.4", "HDMI 1") "]");
            rf_ha_tick();
            settle();
        }
        CHECK(s_icon_syncs == 1, "HA icons: no image for a remote that sleeps, whatever else changes");
        s_icon_result = 0;
        s_asleep = 0;
        rf_ha_heard(1);
        settle();
        const frame_t *lv = nth_type(1, RF_MSG_HA_STATE, count_type(1, RF_MSG_HA_STATE) - 1);
        CHECK(s_icon_syncs == 2 && lv && u16(&lv->p[6]) == 300, "HA icons: ... then the image and the latest state");

        /* it answers a state without having been heard: awake, the image goes too */
        s_icon_result = -1;
        s_asleep = 1;
        s_icon_syncs = 0;
        rf_ha_icons_changed();
        settle();
        s_icon_result = 0;
        s_asleep = 0;
        post_states("[" ST2("0.6", "HDMI 1") "]");
        for (int i = 0; i < 3 && s_icon_syncs < 2; i++) {
            settle();
            rf_ha_tick();
        }
        settle();
        lv = nth_type(1, RF_MSG_HA_STATE, count_type(1, RF_MSG_HA_STATE) - 1);
        CHECK(s_icon_syncs == 2 && lv && u16(&lv->p[6]) == 600, "HA icons: a state it answers brings the image too");

        /* slot 1 sleeps, slot 2 does not: once that is known, slot 2 is served first and slot 1 gets
         * one try a change */
        uint32_t caps2 = g_remote_versions[1].caps;
        g_remote_versions[1].caps = base | RF_CAP_HA_DEVICES;
        g_rf_ha_pages[1] = g_rf_ha_pages[0];
        rf_ha_after_push(2, NULL, 0);
        s_asleep_slot = 1;
        int one = count_type(1, RF_MSG_HA_STATE), two = count_type(2, RF_MSG_HA_STATE);
        post_states("[" ST2("0.2", "HDMI 1") "]");
        settle();
        CHECK(two >= 1 && count_type(1, RF_MSG_HA_STATE) == one + 3 && count_type(2, RF_MSG_HA_STATE) == two + 1,
              "HA state: two remotes, one falls asleep: three tries to it, the other gets the state");
        post_states("[" ST2("0.4", "HDMI 1") "]");
        settle();
        const frame_t *s1 = nth_type(1, RF_MSG_HA_STATE, one + 3), *s2 = nth_type(2, RF_MSG_HA_STATE, two + 1);
        CHECK(count_type(1, RF_MSG_HA_STATE) == one + 4 && count_type(2, RF_MSG_HA_STATE) == two + 2 && s1 && s2 &&
              s2->at < s1->at, "HA state: ... then the awake one first and one try to the sleeper");
        s_asleep_slot = 0;
        rf_ha_heard(1);
        wait_frames(RF_MSG_HA_STATE, one + 5);
        settle();
        s1 = nth_type(1, RF_MSG_HA_STATE, one + 4);
        CHECK(count_type(1, RF_MSG_HA_STATE) == one + 5 && s1 && u16(&s1->p[6]) == 400,
              "HA state: ... which gets the latest once it is heard");
        g_remote_versions[1].caps = caps2;

        /* a remote update begins during the first of two images: the second waits for its end */
        write_file("/data/harmony/custom_icons/myfan.png", "png");
        write_file("/data/harmony/config/ha_icons.json", "{\"ha_light\": \"mylamp\", \"ha_fan\": \"myfan\"}");
        s_icon_syncs = 0;
        s_update_begins = 1;
        bridges = count_type(1, RF_MSG_HA_BRIDGE);
        was = g_rf_ota.status_code;
        rf_ha_icons_changed();
        settle();
        rf_ha_tick();
        settle();
        CHECK(s_icon_syncs == 1 && count_type(1, RF_MSG_HA_BRIDGE) == bridges,
              "HA icons: a remote update begins during an image: nothing after that one");
        g_rf_ota.status_code = was;
        rf_ha_tick();
        CHECK(wait_frames(RF_MSG_HA_BRIDGE, bridges + 1) && s_icon_syncs == 3, "HA icons: ... both once it ended");
        settle();

        /* another choice while the file of the first is read: the later one counts */
        bridges = count_type(1, RF_MSG_HA_BRIDGE);
        s_choose_again = 1;
        rf_ha_icons_changed();
        wait_frames(RF_MSG_HA_BRIDGE, bridges + 1);
        settle();
        br = nth_type(1, RF_MSG_HA_BRIDGE, count_type(1, RF_MSG_HA_BRIDGE) - 1);
        int any_icon = 0;
        for (int i = 1; br && i < 25; i++) any_icon |= br->p[i];
        CHECK(!s_choose_again && br && !any_icon, "HA icons: a choice made while the older one is read is the one sent");

        /* a state posted before the list is read is newer than the one in the list */
        rf_ha_reset();
        s_daemon_bridge = 1;
        s_daemon_states = NULL;
        rf_ha_start();
        post_states("[" ST2("0.9", "HDMI 1") "]");
        s_daemon_states = "{\"ok\":true,\"devices\":["
            "{\"device\":\"2\",\"source\":\"ha\",\"available\":true,\"power\":\"on\",\"level\":0.1},"
            "{\"device\":\"3\",\"source\":\"ha\",\"available\":true,\"power\":\"off\"}]}";
        int before = count_type(1, RF_MSG_HA_STATE);
        for (int i = 0; i < 1000 && count_type(1, RF_MSG_HA_STATE) < before + 2; i++) {
            rf_ha_tick();
            usleep(20000);
        }
        settle();
        const frame_t *nw = nth_type(1, RF_MSG_HA_STATE, before);
        CHECK(count_type(1, RF_MSG_HA_STATE) == before + 2 && nw && nw->p[0] == '2' && u16(&nw->p[6]) == 900,
              "HA state: one posted before the list was read stays");

        /* the full list names every device: the others leave, and a full table has room for a new one */
        {
            cJSON *ids = cJSON_CreateArray(), *list = cJSON_CreateArray();
            for (int i = 0; i < 64; i++) {
                char id[8];
                snprintf(id, sizeof(id), "%d", 100 + i);
                cJSON_AddItemToArray(ids, cJSON_CreateString(id));
                cJSON *one = cJSON_CreateObject();
                cJSON_AddStringToObject(one, "device", id);
                cJSON_AddItemToArray(list, one);
            }
            CHECK(rf_ha_states_set(list, ids) == 2 + 64, "HA state: a full list of 64 others: 2 and 3 leave the table");
            CHECK(rf_ha_states_set(list, ids) == 0, "HA state: ... the same list again changes nothing");
            cJSON_ReplaceItemInArray(ids, 5, cJSON_CreateString("200"));
            cJSON_ReplaceItemInObject(cJSON_GetArrayItem(list, 5), "device", cJSON_CreateString("200"));
            CHECK(rf_ha_states_set(list, ids) == 2 && rf_ha_states_set(list, ids) == 0,
                  "HA state: ... one replaced in a full table: it leaves, the new one is taken");
            cJSON_Delete(ids);
            cJSON *none = cJSON_CreateArray();
            rf_ha_states_set(none, none);
            cJSON_Delete(none);
            cJSON_Delete(list);
        }

        /* a light's white and colour: payload[12..15], and the white's range in kelvin [16..19] */
        {
#define COLOUR_LIGHT(range) "{\"devices\": [{\"id\": \"2\", \"name\": \"Strip\", \"type\": \"HomeAssistant\", \"group\": \"light\"," \
            " \"ha\": {\"key\": \"k2\"}, \"commands\": [{\"name\": \"White\", \"label\": \"White\", \"kind\": \"slider\"," \
            " \"stateField\": \"color_temp\"" range "}, {\"name\": \"Hue\", \"label\": \"Color\", \"kind\": \"slider\"," \
            " \"stateField\": \"hue\"}]}]}"
#define ST_COLOUR(fields) "[{\"device\":\"2\",\"available\":true,\"power\":\"on\"," fields "}]"
            write_file("/data/harmony/config/devices.json", COLOUR_LIGHT(", \"range\": [2000, 6535]"));
            rf_ha_tick();
            settle(); /* the sender may still have one of the 64 on its way: it is not to be counted below */
            int at0 = count_type(1, RF_MSG_HA_STATE);
            post_states(ST_COLOUR("\"color_temp\":0.25,\"hue\":null"));
            wait_frames(RF_MSG_HA_STATE, at0 + 1);
            const frame_t *w = nth_type(1, RF_MSG_HA_STATE, at0);
            CHECK(w && u16(&w->p[12]) == 250 && u16(&w->p[14]) == RF_HA_LEVEL_NONE && u16(&w->p[16]) == 2000 &&
                  u16(&w->p[18]) == 6535 && u16(&w->p[6]) == RF_HA_LEVEL_NONE, "HA state: a light in white, its range in kelvin");
            post_states(ST_COLOUR("\"color_temp\":null,\"hue\":0.5"));
            wait_frames(RF_MSG_HA_STATE, at0 + 2);
            w = nth_type(1, RF_MSG_HA_STATE, at0 + 1);
            CHECK(w && u16(&w->p[12]) == RF_HA_LEVEL_NONE && u16(&w->p[14]) == 500 && u16(&w->p[16]) == 2000,
                  "HA state: ... in colour, the range as well");
            settle();
            write_file("/data/harmony/config/devices.json", COLOUR_LIGHT(", \"range\": [2700, 10000]"));
            rf_ha_tick();
            wait_frames(RF_MSG_HA_STATE, at0 + 3);
            w = nth_type(1, RF_MSG_HA_STATE, at0 + 2);
            CHECK(w && u16(&w->p[14]) == 500 && u16(&w->p[16]) == 2700 && u16(&w->p[18]) == 10000,
                  "HA state: another range alone goes out too");
            settle();
            write_file("/data/harmony/config/devices.json", COLOUR_LIGHT(""));
            rf_ha_tick();
            wait_frames(RF_MSG_HA_STATE, at0 + 4);
            w = nth_type(1, RF_MSG_HA_STATE, at0 + 3);
            CHECK(w && u16(&w->p[16]) == 0 && u16(&w->p[18]) == 0, "HA state: a white without a range: 0");
            settle();
            write_file("/data/harmony/config/devices.json", COLOUR_LIGHT("") " ");
            rf_ha_tick();
            settle();
            CHECK(count_type(1, RF_MSG_HA_STATE) == at0 + 4, "HA state: the device list saved with nothing new for it: no frame");
            write_file("/data/harmony/config/devices.json", devs);
        }
        post_states("[" ST2("0.9", "HDMI 1") "]");
        CHECK(post_states("[{\"device\":\"2\",\"removed\":true}]") == 1 && post_states("[{\"device\":\"2\",\"removed\":true}]") == 0,
              "HA state: a removed device leaves the table");
        settle();
        s_stop = 1;
        shutdown(sv[0], SHUT_RDWR);
        pthread_join(th, NULL);
        close(sv[0]);
        close(sv[1]);
        g_rf_fd = -1;
    }

    /* a device and a level share a custom image: when it did not arrive with the push, the level sends
     * it again; when it did, once is enough */
    {
        char *own = malloc(sizeof(devs) + 64);
        strcpy(own, devs);
        char *at = strstr(own, "\"name\": \"TV\",");
        char rest[8192];
        snprintf(rest, sizeof(rest), "%s", at);
        sprintf(at, "\"icon\": \"mylamp\", %s", rest);
        write_file("/data/harmony/config/devices.json", own);
        free(own);
        write_file("/data/harmony/config/ha_icons.json", "{\"ha_light\": \"mylamp\"}");
        g_paired_remotes[1].active = false;
        rf_ha_icons_changed();
        settle();
        s_icon_result = 0;
        s_icon_syncs = 0;
        run_push();
        CHECK(s_icon_syncs == 1, "HA icons: an image the push brought is not sent twice");
        s_icon_result = -1;
        s_icon_syncs = 0;
        run_push();
        CHECK(s_icon_syncs == 2, "HA icons: an image that did not arrive with the push is tried again");
        g_paired_remotes[1].active = true;
    }

    /* a thermostat (docs/API.md 12.2, capability ha_climate) */
    {
#define TARGET(limits, step) "{\"name\": \"Temperature\", \"label\": \"Temperature\", \"kind\": \"slider\"," \
            " \"stateField\": \"level\", \"range\": " limits ", \"step\": " step ", \"unit\": \"°C\"}"
#define THERMOSTAT(limits, step) "{\"devices\": [{\"id\": \"2\", \"name\": \"Heating\", \"type\": \"HomeAssistant\"," \
            " \"group\": \"climate\", \"ha\": {\"key\": \"k2\"}, \"commands\": [" TARGET(limits, step) "," \
            "{\"name\": \"Mode\", \"label\": \"Mode\", \"kind\": \"select\", \"stateField\": \"mode\", \"options\": [\"Off\", \"Heat\"]}," \
            "{\"name\": \"Fan\", \"label\": \"Fan\", \"kind\": \"select\", \"stateField\": \"fan_mode\", \"options\": [\"Auto\", \"Low\", \"High\"]}," \
            "{\"name\": \"PowerToggle\", \"label\": \"Toggle\", \"kind\": \"switch\"}]}]}"
        write_file("/data/harmony/config/devices.json", THERMOSTAT("[15, 32]", "0.5"));
        write_file("/data/harmony/config/ha_icons.json", "{\"ha_climate\": \"bulb_on.png\"}");
        write_file("/data/harmony/remote_slot1_map.json", "{\"activities\": {}}");
        rf_ha_icons_changed();
        uint8_t was = g_remote_versions[0].caps9;
        g_remote_versions[0].caps9 = RF_CAP9_DEVICE_ICONS;
        run_push();
        h = nth_type(1, RF_MSG_HA_DEVICE, 0);
        CHECK(h && h->p[2] == 4 && kind_at(h, 0) == RF_HA_KIND_NOT_SENDABLE && kind_at(h, 1) == RF_HA_KIND_SELECT &&
              kind_at(h, 2) == RF_HA_KIND_SELECT && fields_of(h) == RF_HA_FIELD_POWER << 9 && count_text(1, RF_HA_TEXT_RANGE) == 0 &&
              count_text(1, RF_HA_TEXT_OPTION) == 5, "thermostat: a remote that does not know it gets no target, its modes without a state");
        CHECK(value_frame("2", 0, RF_HA_KIND_SLIDER, 500, "Temperature") == RF_HA_VALUE_NO_COMMAND && s_cmds == 0 &&
              value_frame("2", 1, RF_HA_KIND_SELECT, 1, "Mode") == RF_HA_VALUE_SENT && strcmp(s_value, "\"Heat\"") == 0,
              "thermostat: ... and may set the mode, not the target");
        g_remote_versions[0].caps9 |= RF_CAP9_HA_CLIMATE;
        CHECK(value_frame("2", 1, RF_HA_KIND_SELECT, 1, "Mode") == RF_HA_VALUE_NO_COMMAND,
              "thermostat: the remote knows it after its update: another page, until the push");
        run_push();
        h = nth_type(1, RF_MSG_HA_DEVICE, 0);
        CHECK(h && kind_at(h, 0) == RF_HA_KIND_SLIDER &&
              fields_of(h) == (RF_HA_FIELD_LEVEL | RF_HA_FIELD_MODE << 3 | RF_HA_FIELD_FAN_MODE << 6 | RF_HA_FIELD_POWER << 9),
              "thermostat: the fields of the target, the mode, the fan speed and the switch");
        CHECK(ha_text(1, RF_HA_TEXT_RANGE, 0, 0, 0, txt, sizeof(txt)) == 1 && strcmp(txt, "15 32 0.5 °C") == 0 &&
              count_text(1, RF_HA_TEXT_RANGE) == 1, "RF_MSG_HA_TEXT: the target's range, step and unit");
        CHECK(value_frame("2", 0, RF_HA_KIND_SLIDER, 441, "Temperature") == RF_HA_VALUE_SENT && strcmp(s_value, "0.441") == 0,
              "thermostat: the target is sent as a slider's value");

        int sv[2];
        if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sv) != 0) { perror("socketpair"); exit(1); }
        memset(s_frame_count, 0, sizeof(s_frame_count));
        s_stop = 0;
        g_rf_fd = sv[0];
        s_radio_fd = sv[1];
        pthread_t th;
        test_thread(&th, NULL, radio_worker, NULL);
#define ST_CLIMATE(power, fields) "[{\"device\":\"2\",\"available\":true,\"power\":\"" power "\"," fields "}]"
        rf_ha_slot_started(1, 1);
        CHECK(wait_frames(RF_MSG_HA_BRIDGE, 1) && u16(&nth_type(1, RF_MSG_HA_BRIDGE, 0)->p[17]) == 467,
              "RF_MSG_HA_BRIDGE: the icon chosen for the thermostats, the last one");
        settle();
        int at0 = count_type(1, RF_MSG_HA_STATE);
        post_states(ST_CLIMATE("on", "\"level\":0.441,\"mode\":\"Heat\",\"fan_mode\":\"High\",\"temperature\":21.34"));
        wait_frames(RF_MSG_HA_STATE, at0 + 1);
        const frame_t *w = nth_type(1, RF_MSG_HA_STATE, at0);
        CHECK(w && w->p[5] == 1 && u16(&w->p[6]) == 441 && w->p[11] == RF_HA_INPUT_NONE && w->p[20] == 1 && w->p[21] == 2 &&
              u16(&w->p[22]) == 213 && w->p[24] == 0, "HA state: a thermostat's target, mode, fan speed and room");
        settle();
        post_states(ST_CLIMATE("off", "\"level\":0.441,\"mode\":\"Off\",\"fan_mode\":\"Turbo\",\"temperature\":-0.5"));
        wait_frames(RF_MSG_HA_STATE, at0 + 2);
        w = nth_type(1, RF_MSG_HA_STATE, at0 + 1);
        CHECK(w && w->p[5] == 0 && u16(&w->p[6]) == 441 && w->p[20] == 0 && w->p[21] == RF_HA_INPUT_NONE &&
              (int16_t)u16(&w->p[22]) == -5, "HA state: ... off keeps the target; a fan speed not among its options is none; below zero");
        settle();
        post_states(ST_CLIMATE("off", "\"level\":null,\"mode\":\"Off\",\"fan_mode\":null,\"temperature\":null"));
        wait_frames(RF_MSG_HA_STATE, at0 + 3);
        w = nth_type(1, RF_MSG_HA_STATE, at0 + 2);
        CHECK(w && u16(&w->p[6]) == RF_HA_LEVEL_NONE && w->p[20] == 0 && w->p[21] == RF_HA_INPUT_NONE && u16(&w->p[22]) == RF_HA_TEMP_NONE,
              "HA state: ... nothing known but the mode");
        settle();
        post_states(ST_CLIMATE("on", "\"level\":0.5,\"mode\":\"Heat\",\"fan_mode\":\"Low\",\"temperature\":21"));
        wait_frames(RF_MSG_HA_STATE, at0 + 4);
        settle();
        /* the room alone */
        post_states(ST_CLIMATE("on", "\"level\":0.5,\"mode\":\"Heat\",\"fan_mode\":\"Low\",\"temperature\":21.5"));
        CHECK(wait_frames(RF_MSG_HA_STATE, at0 + 5) && u16(&nth_type(1, RF_MSG_HA_STATE, at0 + 4)->p[22]) == 215,
              "HA state: ... only the room's temperature is new: sent");
        settle();
        post_states(ST_CLIMATE("on", "\"level\":0.5,\"mode\":\"Heat\",\"fan_mode\":\"Low\",\"temperature\":7000"));
        CHECK(wait_frames(RF_MSG_HA_STATE, at0 + 6) && u16(&nth_type(1, RF_MSG_HA_STATE, at0 + 5)->p[22]) == RF_HA_TEMP_NONE,
              "HA state: ... a room's temperature that does not fit the frame is none");
        settle();
        post_states(ST_CLIMATE("on", "\"level\":0.5,\"mode\":\"Heat\",\"fan_mode\":\"Low\",\"temperature\":21"));
        wait_frames(RF_MSG_HA_STATE, at0 + 7);
        settle();
        /* other limits: 0.5 is another temperature than the remote would show */
        write_file("/data/harmony/config/devices.json", THERMOSTAT("[5, 30]", "0.5"));
        rf_keymap_invalidate_devices_cache();
        rf_ha_tick();
        wait_frames(RF_MSG_HA_STATE, at0 + 8);
        w = nth_type(1, RF_MSG_HA_STATE, at0 + 7);
        CHECK(w && u16(&w->p[6]) == RF_HA_LEVEL_NONE && w->p[20] == RF_HA_INPUT_NONE && w->p[21] == RF_HA_INPUT_NONE &&
              u16(&w->p[22]) == 210, "HA state: another range since the push: no target, no mode, until the next one");
        CHECK(value_frame("2", 0, RF_HA_KIND_SLIDER, 441, "Temperature") == RF_HA_VALUE_NO_COMMAND && s_cmds == 0,
              "thermostat: ... and a target from the old range is refused");
        settle();
        s_stop = 1;
        shutdown(sv[0], SHUT_RDWR);
        pthread_join(th, NULL);
        close(sv[0]);
        close(sv[1]);
        g_rf_fd = -1;

        /* 24 devices of 10 targets: their ranges do not fit beside the groups, so none goes */
        char *big = malloc(262144);
        strcpy(big, "{\"devices\": [");
        for (int d = 0; d < 24; d++) {
            sprintf(big + strlen(big), "%s{\"id\": \"%d\", \"name\": \"HA %d\", \"type\": \"HomeAssistant\", \"group\": \"climate\","
                    " \"ha\": {\"key\": \"h%d\"}, \"commands\": [", d ? "," : "", 10 + d, d, d);
            for (int k = 0; k < 10; k++) sprintf(big + strlen(big), "%s" TARGET("[%d, 32]", "1"), k ? "," : "", k);
            strcat(big, "]}");
        }
        strcat(big, "]}");
        write_file("/data/harmony/config/devices.json", big);
        free(big);
        run_push();
        int greyed = 0;
        for (int i = 0; i < 240; i++) greyed += kind_at(nth_type(1, RF_MSG_HA_DEVICE, i / 10), i % 10) == RF_HA_KIND_NOT_SENDABLE;
        CHECK(count_type(1, RF_MSG_HA_DEVICE) == 24 && greyed == 240 && count_text(1, RF_HA_TEXT_RANGE) == 0 &&
              count_text(1, RF_HA_TEXT_GROUP) == 24, "budget: too many ranges: none, and the targets are 0xF");
        g_remote_versions[0].caps9 = was;
    }

    test_plugin_pages();
    test_plugin_states();
    test_plugin_light();
    test_plugin_budget();

    /* the custom icon of a device group (docs/API.md 7.6): to the remotes that show the group. Slot 2
     * takes groups too, but no Home Assistant device: "Lamps" has nothing there */
    mkdir("/data/harmony/custom_icons", 0755);
    write_file("/data/harmony/custom_icons/mygroup1.png", "png");
    write_file("/data/harmony/custom_icons/mygroup2.png", "png");
    write_file("/data/harmony/custom_icons/mygroup3.png", "png");
    snprintf(devs, sizeof(devs), "{\"devices\": [{\"id\": \"1\", \"name\": \"TV\", \"commands\": []}, %s]}", ha_dev("2", "true"));
    write_file("/data/harmony/config/devices.json", devs);
    for (int slot = 1; slot <= 2; slot++)
        write_file(slot == 1 ? "/data/harmony/remote_slot1_map.json" : "/data/harmony/remote_slot2_map.json",
                   "{\"deviceGroups\": [{\"name\": \"Lamps\", \"icon\": \"mygroup1.png\", \"devices\": [\"2\"]},"
                   " {\"name\": \"Cinema\", \"icon\": \"mygroup2.png\", \"devices\": [\"1\"]},"
                   " {\"name\": \"Empty\", \"icon\": \"mygroup3.png\", \"devices\": []}]}");
    s_icon_result = 0;
    g_remote_versions[0].caps |= RF_CAP_HA_DEVICES;
    g_remote_versions[1].caps &= ~(uint32_t)RF_CAP_HA_DEVICES;
    g_remote_versions[0].caps13 = g_remote_versions[1].caps13 = RF_CAP13_DEV_GROUPS;
    run_push();
    const frame_t *grp = nth_type(1, RF_MSG_DEV_GROUP, 0);
    CHECK(count_type(1, RF_MSG_DEV_GROUP) == 2 && grp && u16(&grp->p[5]) >= 0x8000, "device groups: the custom icon's id");
    CHECK(count_type(2, RF_MSG_DEV_GROUP) == 1, "device groups: none for a remote that has no device of it");
    CHECK(s_group_icons[1] == 2 && s_group_icons[2] == 1, "device groups: an image goes to the remotes that show its group");

    /* one more than a remote keeps, each with an image */
    char groups[2048] = "{\"deviceGroups\": [";
    for (int i = 0; i <= RF_DEV_GROUPS_MAX; i++) {
        char file[64];
        snprintf(file, sizeof(file), "/data/harmony/custom_icons/mygroup%d.png", 10 + i);
        write_file(file, "png");
        size_t at = strlen(groups);
        snprintf(groups + at, sizeof(groups) - at, "%s{\"name\": \"G%d\", \"icon\": \"mygroup%d.png\", \"devices\": [\"1\"]}",
                 i ? "," : "", i, 10 + i);
    }
    strcat(groups, "]}");
    write_file("/data/harmony/remote_slot1_map.json", groups);
    s_group_icons[1] = 0;
    run_push();
    CHECK(count_type(1, RF_MSG_DEV_GROUP) == RF_DEV_GROUPS_MAX && s_group_icons[1] == RF_DEV_GROUPS_MAX,
          "device groups: no more groups and images than a remote keeps");

    /* a Home Assistant device hidden on one remote: neither in its list nor with a page or a state there */
    g_remote_versions[1].caps |= RF_CAP_HA_DEVICES;
    write_file("/data/harmony/remote_slot1_map.json", "{\"hiddenDevices\": [\"2\"]}");
    run_push();
    CHECK(count_type(1, RF_MSG_HA_DEVICE) == 0 && count_type(2, RF_MSG_HA_DEVICE) > 0, "hidden devices: a page only where it is shown");
    static rf_ha_page_t page;
    int open1 = rf_ha_page_open(1, "2", &page);
    if (open1) rf_ha_page_close();
    int open2 = rf_ha_page_open(2, "2", &page);
    if (open2) rf_ha_page_close();
    CHECK(!open1 && open2, "hidden devices: a page of one is not there for states and values either");
    /* what the last push carried is kept: a slot without a page is no longer one before its first push */
    radio_start();
    rf_ha_bridge_set(1);
    settle();
    const int states1 = count_type(1, RF_MSG_HA_STATE), states2 = count_type(2, RF_MSG_HA_STATE);
    post_states("[{\"device\":\"2\",\"source\":\"ha\",\"available\":true,\"power\":\"on\",\"level\":0.35}]");
    settle();
    CHECK(count_type(1, RF_MSG_HA_STATE) == states1 && count_type(2, RF_MSG_HA_STATE) > states2,
          "hidden devices: a new state goes only where the device is shown");
    radio_stop();

    if (s_fail)
        for (int i = 0; i < s_frame_count[1]; i++)
            if (s_frames[1][i].type == RF_MSG_HA_STATE || s_frames[1][i].type == RF_MSG_HA_BRIDGE)
                printf("    %02x seq %d: %.4s %d %d level %u input %d\n", s_frames[1][i].type, s_frames[1][i].seq,
                       (const char *)s_frames[1][i].p, s_frames[1][i].p[4], s_frames[1][i].p[5], u16(&s_frames[1][i].p[6]),
                       s_frames[1][i].p[11]);
    printf(s_fail ? "[-] test_rf_push_ha FAILED\n" : "[+] test_rf_push_ha passed\n");
    return s_fail;
}
