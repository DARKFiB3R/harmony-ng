/* config_push_worker() and the protocol of RF_CAP_ACT_UI_OPTS / RF_CAP_BUTTON_LAYOUT: what a new
 * remote (slot 1, both bits) and an older one (slot 2, neither) get from the same maps.
 * - 26 devices in one activity: the new remote gets all 26 and the activity's list in two
 *   RF_MSG_ACT_DEVICES_CHUNK frames (22, then the append bit and 4); the older one gets the first
 *   16 devices and one frame of at most 16 indexes, all below 16 (it reads no append bit).
 * - RF_MSG_ACT_FLAGS (numpadDisabled, numpadFirst of a map saved before startPage, favoritesEnabled;
 *   startPage "numpad" and "favorites", startPage over numpadFirst, an unknown page sends nothing),
 *   RF_MSG_CONFIRM_KEY (a confirm on "Back" covers its three codes, sent as the
 *   fallback "-1" since the map's only activity is the Hub's key fallback; a device page's confirm
 *   as context "d:<id>", Back and PrevChannel there share 0x0224 and send it once), the favourites (RF_CTYPE_FAVORITE) and the layout byte of
 *   RF_MSG_BUTTON_ICON: new remote only.
 * - SETTINGS_PUSH payload[24] carries RF_SET_UI_OPTS_VALID and the font size.
 * - Devices 1 and 21 have a command and a power-on delay (21 the longest): the new remote gets
 *   both command lists and both Warmup steps; the older one only device 1's commands and no
 *   Warmup step for the activity (all or none: it cannot know whether device 21 is on).
 * A second push: 16 activities, a confirm on Back and VolumeUp in "-1" (sent once, in "-1", not
 *   copied into every activity); activity 1 adds PrevChannel (0x0224, which Back also has) and Mute
 *   and binds VolumeUp without confirm (RF_CONFIRM_KEY_OFF); activities 2..16 add Mute, Play and
 *   Pause and bind Back without confirm (three OFF entries). 97 entries wanted: the new remote gets
 *   64, each code once per context, a key's codes all or none (the cut falls on the Back of
 *   activity 11: none of its three go). Device 16 (the last an older remote has) as the only
 *   warm-up device of activity 1: the older remote gets that Warmup step.
 * A fourth push: which activities are music (RF_ACT_FLAG_MUSIC), with and without a map.
 * Then the pages the user named (RF_MSG_ACT_PAGE), only to a remote with RF_CAP9_ACT_PAGES.
 * Then the app each activity opens with (RF_MSG_ACT_APP), only to a remote with RF_CAP9_ACT_APPS.
 * Then the touch keys (RF_MSG_TOUCH_KEY_BIND), only to a remote with RF_CAP13_TOUCH_KEYS.
 * Then the groups of the device list (RF_MSG_DEV_GROUP), only to a remote with RF_CAP13_DEV_GROUPS.
 * Same harness as test_rf_push_button_icons.c: the real hub_rf sources, /dev/rfspi a socket pair,
 * a radio thread that ACKs every frame. */
#undef main
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>

#include "rf_state.h"
#include "rf_spi.h"
#include "rf_config_push.h"
#include "rf_keymap.h"
#include "remote_stock_icons.h"

#define MAX_FRAMES 2048

typedef struct {
    uint8_t type;
    uint8_t p[25];
} frame_t;

static int s_radio_fd = -1;
static volatile int s_stop;
static frame_t s_frames[3][MAX_FRAMES];
static int s_frame_count[3];

static void *radio_worker(void *arg) {
    (void)arg;
    uint8_t buf[64];
    while (!s_stop) {
        ssize_t n = recv(s_radio_fd, buf, sizeof(buf), 0);
        if (n <= 0) break;
        if (n >= 30 && buf[0] == 0x12) {
            int slot = buf[1] & 0x0F;
            if (slot >= 1 && slot <= 2 && s_frame_count[slot] < MAX_FRAMES) {
                frame_t *fr = &s_frames[slot][s_frame_count[slot]++];
                fr->type = buf[3];
                memcpy(fr->p, &buf[5], 25);
            }
            rf_signal_ack(buf[2] & 0x0F, 0, NULL);
        }
    }
    return NULL;
}

static void write_file(const char *path, const char *text) {
    FILE *f = fopen(path, "w");
    if (!f) { perror(path); exit(1); }
    fputs(text, f);
    fclose(f);
}

static void run_push(void) {
    memset(s_frame_count, 0, sizeof(s_frame_count));
    s_stop = 0;
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sv) != 0) { perror("socketpair"); exit(1); }
    g_rf_fd = sv[0];
    s_radio_fd = sv[1];
    pthread_t th;
    pthread_create(&th, NULL, radio_worker, NULL);
    config_push_worker(NULL);
    s_stop = 1;
    shutdown(sv[0], SHUT_RDWR);
    pthread_join(th, NULL);
    close(sv[0]);
    close(sv[1]);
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

/* the RF_MSG_ACT_FLAGS byte sent to slot for activity id, -1 when none */
static int act_flags_of(int slot, const char *id) {
    for (int i = 0; i < s_frame_count[slot]; i++) {
        const frame_t *fr = &s_frames[slot][i];
        if (fr->type == RF_MSG_ACT_FLAGS && strcmp((const char *)fr->p, id) == 0) return fr->p[12];
    }
    return -1;
}

/* the flags byte of the CONFIRM_KEY entry to slot for code in context ctx, -1 when none */
static int confirm_key_flags(int slot, const char *ctx, uint16_t code) {
    for (int i = 0; i < s_frame_count[slot]; i++) {
        const frame_t *fr = &s_frames[slot][i];
        if (fr->type != RF_MSG_CONFIRM_KEY) continue;
        for (int k = 0; k < fr->p[0] && k < 2; k++) {
            const uint8_t *e = &fr->p[1 + k * 12];
            if (strncmp((const char *)e, ctx, 9) == 0 && (uint16_t)(e[10] | (e[11] << 8)) == code) return e[9];
        }
    }
    return -1;
}

/* whether a CONFIRM_KEY frame to slot asks a confirm for code in context ctx */
static int confirm_key_sent(int slot, const char *ctx, uint16_t code) {
    return confirm_key_flags(slot, ctx, code) == 0;
}

/* the action of the RF_MSG_TOUCH_KEY_BIND entry to slot for ctx and the key and flags byte, -1 when none */
static int touch_bind(int slot, uint8_t ctx, uint8_t key) {
    for (int i = 0; i < s_frame_count[slot]; i++) {
        const frame_t *fr = &s_frames[slot][i];
        if (fr->type == RF_MSG_TOUCH_KEY_BIND && fr->p[0] == ctx && fr->p[1] == key) return fr->p[2];
    }
    return -1;
}

static int s_fail;
#define CHECK(cond, msg) do { if (!(cond)) { printf("[-] %s\n", msg); s_fail = 1; } else printf("[+] %s\n", msg); } while (0)

int main(void) {
    char devs[8192] = "{\"devices\": [";
    char ids[1024] = "";
    for (int d = 0; d < 26; d++) {
        char one[128];
        snprintf(one, sizeof(one), "%s{\"id\": \"%d\", \"name\": \"Dev%d\", \"powerOnDelay\": %d, \"commands\": [%s]}",
                 d ? "," : "", 100 + d, d, d == 20 ? 9000 : d == 0 ? 3000 : 0, (d == 0 || d == 20) ? "\"Play\"" : "");
        strcat(devs, one);
        snprintf(one, sizeof(one), "%s\"%d\"", d ? "," : "", 100 + d);
        strcat(ids, one);
    }
    strcat(devs, "]}");
    write_file("/data/harmony/config/devices.json", devs);
    char acts[2048];
    snprintf(acts, sizeof(acts), "{\"activities\": [{\"id\": \"1\", \"name\": \"Watch\", \"deviceIds\": [%s]}]}", ids);
    write_file("/data/harmony/config/activities.json", acts);
    const char *map =
        "{\"activities\": {\"1\": {"
        "\"Back\": {\"deviceId\": \"100\", \"command\": \"Back\", \"confirm\": true},"
        "\"numpadDisabled\": true, \"numpadFirst\": true, \"favoritesEnabled\": true,"
        "\"screen_buttons\": [{\"label\": \"Careful\", \"deviceId\": \"100\", \"command\": \"PowerToggle\", \"confirm\": true}],"
        "\"favorites\": [{\"label\": \"Fav\", \"deviceId\": \"100\", \"command\": \"PowerToggle\"}]"
        "}}, \"devices\": {\"100\": {\"Play\": {\"deviceId\": \"100\", \"command\": \"Play\", \"confirm\": true},"
        "\"Back\": {\"deviceId\": \"100\", \"command\": \"Back\", \"confirm\": true},"
        "\"PrevChannel\": {\"deviceId\": \"100\", \"command\": \"PrevChannel\", \"confirm\": true}}}}";
    write_file("/data/harmony/remote_slot1_map.json", map);
    write_file("/data/harmony/remote_slot2_map.json", map);
    write_file("/data/harmony/remote_slot1_config.json", "{\"theme\": \"tide\", \"fontSize\": \"large\", \"numpadEnabled\": false}");
    write_file("/data/harmony/remote_slot2_config.json", "{\"fontSize\": \"large\", \"numpadEnabled\": false}");

    for (int i = 0; i < 2; i++) {
        g_paired_remotes[i].slot = (uint8_t)(i + 1);
        g_paired_remotes[i].active = true;
        g_paired_remotes[i].heard = true;
        g_paired_remotes[i].model = REMOTE_MODEL_JUNIPER;
        g_paired_remotes[i].equad_id = RF_EQUAD_JUNIPER;
    }
    uint16_t base = RF_CAP_ACT_DEVICES | RF_CAP_LONG_NAMES | RF_CAP_DEVICE_CMDS | RF_CAP_BUTTON_ICONS | RF_CAP_SWITCH_START;
    g_remote_versions[0].caps = base | RF_CAP_ACT_UI_OPTS | RF_CAP_BUTTON_LAYOUT; /* slot 1: this PR */
    g_remote_versions[1].caps = base;                                             /* slot 2: older */
    g_has_paired_device = true;
    g_remote_slot = 1;
    g_config_version = 7;

    run_push();

    /* devices */
    const frame_t *dl = nth_type(1, RF_MSG_DEVICE_LIST_CHUNK, 0);
    CHECK(count_type(1, RF_MSG_DEVICE_LIST_CHUNK) == 26 && dl && dl->p[1] == 26, "new remote: all 26 devices");
    dl = nth_type(2, RF_MSG_DEVICE_LIST_CHUNK, 0);
    CHECK(count_type(2, RF_MSG_DEVICE_LIST_CHUNK) == RF_LEGACY_MAX_DEVICES && dl && dl->p[1] == RF_LEGACY_MAX_DEVICES,
          "older remote: the first 16 devices, a count of 16");
    const frame_t *a0 = nth_type(1, RF_MSG_ACT_DEVICES_CHUNK, 0), *a1 = nth_type(1, RF_MSG_ACT_DEVICES_CHUNK, 1);
    CHECK(count_type(1, RF_MSG_ACT_DEVICES_CHUNK) == 2 && a0 && a0->p[2] == 22 && a1 && a1->p[2] == (0x80 | 4) &&
          a1->p[3] == 22 && a1->p[6] == 25, "new remote: the activity's 26 devices as 22, then the append bit and 4");
    a0 = nth_type(2, RF_MSG_ACT_DEVICES_CHUNK, 0);
    int below = 1;
    for (int k = 0; a0 && k < a0->p[2]; k++) below &= a0->p[3 + k] < RF_LEGACY_MAX_DEVICES;
    CHECK(count_type(2, RF_MSG_ACT_DEVICES_CHUNK) == 1 && a0 && a0->p[2] == 16 && below,
          "older remote: one frame, 16 indexes, all below 16, no append bit");

    /* device commands and Warmup steps of devices past the 16th */
    int cmd_dev[2][32] = {{0}};
    int warm_dev[2][33] = {{0}};
    for (int sl = 1; sl <= 2; sl++) {
        for (int i = 0; i < s_frame_count[sl]; i++) {
            const frame_t *fr = &s_frames[sl][i];
            if (fr->type == RF_MSG_DEVICE_CMD_CHUNK && fr->p[0] < 32) cmd_dev[sl - 1][fr->p[0]]++;
            if (fr->type == RF_MSG_STEP_LIST_CHUNK && strncmp((const char *)&fr->p[14], "Warmup", 7) == 0 && fr->p[21] <= 32)
                warm_dev[sl - 1][fr->p[21]]++;
        }
    }
    CHECK(cmd_dev[0][0] == 1 && cmd_dev[0][20] == 1, "new remote: the commands of devices 1 and 21");
    CHECK(cmd_dev[1][0] == 1 && cmd_dev[1][20] == 0, "older remote: device 1's commands, none for device 21");
    CHECK(warm_dev[0][1] == 1 && warm_dev[0][21] == 1, "new remote: Warmup steps for devices 1 and 21");
    int warm2 = 0;
    for (int k = 0; k <= 32; k++) warm2 += warm_dev[1][k];
    CHECK(warm2 == 0, "older remote: no Warmup step for an activity with device 21 among them");

    /* activity flags, confirm keys, favourites, layout byte */
    const frame_t *af = nth_type(1, RF_MSG_ACT_FLAGS, 0);
    CHECK(af && strcmp((const char *)af->p, "1") == 0 &&
          af->p[12] == (RF_ACT_FLAG_NUMPAD_DISABLED | RF_ACT_START_NUMPAD | RF_ACT_FLAG_FAVORITES_ENABLED),
          "new remote: RF_MSG_ACT_FLAGS with number pad off, numpadFirst as the number pad start page and favourites on");
    /* the map has one activity and neither "-1" nor "default": the Hub's key lookup falls back to
       that activity (rf_keymap.c fallback_activity_obj()), so its confirm keys go as the fallback */
    CHECK(confirm_key_sent(1, "-1", 0x0225) && confirm_key_sent(1, "-1", 0x0224) && confirm_key_sent(1, "-1", 0x0046) &&
          confirm_key_flags(1, "1", 0x0225) < 0,
          "new remote: a confirm on Back covers 0x0225, 0x0224 (PrevChannel key) and 0x0046, as the fallback of a one-activity map");
    CHECK(confirm_key_sent(1, "d:100", 0x00B0), "new remote: a device page's confirm in context d:100");
    int d224 = 0;
    for (int i = 0; i < s_frame_count[1]; i++) {
        const frame_t *fr = &s_frames[1][i];
        if (fr->type != RF_MSG_CONFIRM_KEY) continue;
        for (int k = 0; k < fr->p[0] && k < 2; k++) {
            const uint8_t *e = &fr->p[1 + k * 12];
            if (strncmp((const char *)e, "d:100", 9) == 0 && (uint16_t)(e[10] | (e[11] << 8)) == 0x0224) d224++;
        }
    }
    CHECK(d224 == 1 && confirm_key_sent(1, "d:100", 0x0225),
          "new remote: Back and PrevChannel on one device page send their shared 0x0224 once");
    int fav = 0, screen_idx = -1;
    for (int i = 0; i < s_frame_count[1]; i++) {
        const frame_t *fr = &s_frames[1][i];
        if (fr->type != RF_MSG_BUTTON_LIST_CHUNK) continue;
        if (fr->p[2] == RF_CTYPE_FAVORITE) fav++;
        if (fr->p[2] == RF_CTYPE_SCREEN_BTN) screen_idx = fr->p[0];
    }
    CHECK(fav == 1, "new remote: the favourite in the button list");
    int layout_ok = 0;
    for (int i = 0; i < s_frame_count[1]; i++) {
        const frame_t *fr = &s_frames[1][i];
        if (fr->type == RF_MSG_BUTTON_ICON && fr->p[0] == screen_idx && (fr->p[3] & RF_BTN_FLAG_CONFIRM)) layout_ok = 1;
    }
    CHECK(screen_idx >= 0 && layout_ok, "new remote: BUTTON_ICON byte 3 carries the button's confirm");
    int fav2 = 0, flags2 = 0;
    for (int i = 0; i < s_frame_count[2]; i++) {
        const frame_t *fr = &s_frames[2][i];
        if (fr->type == RF_MSG_BUTTON_LIST_CHUNK && fr->p[2] == RF_CTYPE_FAVORITE) fav2++;
        if (fr->type == RF_MSG_BUTTON_ICON && fr->p[3]) flags2++;
    }
    CHECK(count_type(2, RF_MSG_ACT_FLAGS) == 0 && count_type(2, RF_MSG_CONFIRM_KEY) == 0 && fav2 == 0 && flags2 == 0,
          "older remote: no ACT_FLAGS, CONFIRM_KEY, favourite or layout byte");

    /* settings bytes 21 and 24 */
    const frame_t *sp = nth_type(1, RF_MSG_SETTINGS_PUSH, 0);
    CHECK(sp && sp->p[21] == 7, "SETTINGS_PUSH byte 21 carries Tide");
    CHECK(sp && (sp->p[24] & RF_SET_UI_OPTS_VALID) && (sp->p[24] & RF_SET_FONT_MASK) == RF_FONT_LARGE &&
          (sp->p[24] & RF_SET_NUMPAD_DISABLED), "SETTINGS_PUSH byte 24: the valid bit, Large, number pad off");

    /* second push: the confirm key cap, and the 16th device's warm-up on an older remote */
    {
        char devs2[4096] = "{\"devices\": [";
        for (int d = 0; d < 16; d++) {
            char one[160];
            snprintf(one, sizeof(one), "%s{\"id\": \"%d\", \"name\": \"Dev%d\", \"powerOnDelay\": %d, \"commands\": []}",
                     d ? "," : "", 300 + d, d, d == 15 ? 4000 : 0);
            strcat(devs2, one);
        }
        strcat(devs2, "]}");
        write_file("/data/harmony/config/devices.json", devs2);
        char acts2[4096] = "{\"activities\": [";
        for (int a = 0; a < 16; a++) {
            char one[160];
            snprintf(one, sizeof(one), "%s{\"id\": \"%d\", \"name\": \"Act%d\", \"deviceIds\": [%s]}",
                     a ? "," : "", 1 + a, 1 + a, a == 0 ? "\"315\"" : "");
            strcat(acts2, one);
        }
        strcat(acts2, "]}");
        write_file("/data/harmony/config/activities.json", acts2);
        char map2[8192] =
            "{\"activities\": {\"-1\": {"
            "\"Back\": {\"deviceId\": \"300\", \"command\": \"Back\", \"confirm\": true},"
            "\"VolumeUp\": {\"deviceId\": \"300\", \"command\": \"VolumeUp\", \"confirm\": true}},"
            "\"1\": {\"PrevChannel\": {\"deviceId\": \"300\", \"command\": \"PrevChannel\", \"confirm\": true},"
            "\"Mute\": {\"deviceId\": \"300\", \"command\": \"Mute\", \"confirm\": true},"
            "\"VolumeUp\": {\"deviceId\": \"300\", \"command\": \"VolumeUp\"}}";
        for (int a = 2; a <= 16; a++) {
            char one[400];
            snprintf(one, sizeof(one), ",\"%d\": {"
                     "\"Mute\": {\"deviceId\": \"300\", \"command\": \"Mute\", \"confirm\": true},"
                     "\"Play\": {\"deviceId\": \"300\", \"command\": \"Play\", \"confirm\": true},"
                     "\"Pause\": {\"deviceId\": \"300\", \"command\": \"Pause\", \"confirm\": true},"
                     "\"Back\": {\"deviceId\": \"300\", \"command\": \"Back\"}}", a);
            strcat(map2, one);
        }
        strcat(map2, "}}");
        write_file("/data/harmony/remote_slot1_map.json", map2);
        write_file("/data/harmony/remote_slot2_map.json", map2);
        g_config_version = 8;
        run_push();

        int total = 0, dup = 0;
        int back[18][3] = {{0}};
        char seen_ctx[80][12];
        uint16_t seen_code[80];
        for (int i = 0; i < s_frame_count[1]; i++) {
            const frame_t *fr = &s_frames[1][i];
            if (fr->type != RF_MSG_CONFIRM_KEY) continue;
            for (int k = 0; k < fr->p[0] && k < 2; k++) {
                const uint8_t *e = &fr->p[1 + k * 12];
                uint16_t code = (uint16_t)(e[10] | (e[11] << 8));
                char ctx[12] = {0};
                memcpy(ctx, e, 10);
                for (int j = 0; j < total && j < 80; j++)
                    if (seen_code[j] == code && strcmp(seen_ctx[j], ctx) == 0) dup++;
                if (total < 80) { snprintf(seen_ctx[total], 12, "%s", ctx); seen_code[total] = code; }
                total++;
                int ai = strcmp(ctx, "-1") == 0 ? 0 : atoi(ctx);
                if (ai >= 0 && ai <= 17) {
                    if (code == 0x0225) back[ai][0] = 1;
                    if (code == 0x0224) back[ai][1] = 1;
                    if (code == 0x0046) back[ai][2] = 1;
                }
            }
        }
        int split = 0;
        for (int a = 0; a <= 17; a++) {
            if (a == 1) continue; /* its PrevChannel (0x0224 alone) is a key of its own */
            int n = back[a][0] + back[a][1] + back[a][2];
            if (n != 0 && n != 3) split++;
        }
        uint16_t vup = rf_button_name_to_code("VolumeUp");
        CHECK(total == RF_CONFIRM_KEYS_MAX, "confirm keys: 97 wanted, the remote's 64 sent");
        CHECK(dup == 0, "confirm keys: each code once per context (PrevChannel and Back share 0x0224)");
        CHECK(split == 0 && back[0][0] && back[0][1] && back[0][2] && back[10][0] && !back[11][0],
              "confirm keys: Back's three codes all or none per context, the cut at activity 11");
        CHECK(confirm_key_sent(1, "-1", vup) && confirm_key_flags(1, "2", vup) < 0 &&
              confirm_key_flags(1, "3", 0x0225) == RF_CONFIRM_KEY_OFF,
              "confirm keys: the fallback's once in -1; an activity's override of it as RF_CONFIRM_KEY_OFF");
        CHECK(confirm_key_sent(1, "1", 0x0224) && confirm_key_flags(1, "1", 0x0225) < 0 &&
              confirm_key_flags(1, "1", vup) == RF_CONFIRM_KEY_OFF,
              "confirm keys: activity 1 adds PrevChannel and turns VolumeUp off, Back stays the fallback's");

        int warm16 = 0;
        for (int i = 0; i < s_frame_count[2]; i++) {
            const frame_t *fr = &s_frames[2][i];
            if (fr->type == RF_MSG_STEP_LIST_CHUNK && strncmp((const char *)&fr->p[14], "Warmup", 7) == 0 && fr->p[21] == 16)
                warm16++;
        }
        CHECK(warm16 == 1, "older remote: the Warmup step of device 16, the last device it has");
    }


    /* third push: RF_MAX_ACTIVITIES + 2 activities in activities.json -> Hub pushes RF_MAX_ACTIVITIES (32),
       including RF_MSG_ACT_FLAGS for the last activity */
    {
        char acts3[4096] = "{\"activities\": [";
        for (int a = 0; a < RF_MAX_ACTIVITIES + 2; a++) {
            char one[128];
            snprintf(one, sizeof(one), "%s{\"id\": \"%d\", \"name\": \"Act%d\", \"page\": \"%s\", \"deviceIds\": []}",
                     a ? "," : "", 1 + a, 1 + a, a % 2 ? "Odd" : "Even");
            strcat(acts3, one);
        }
        strcat(acts3, "]}");
        write_file("/data/harmony/config/activities.json", acts3);
        char map3[1024];
        snprintf(map3, sizeof(map3),
                 "{\"activities\": {\"1\": {\"startPage\": \"favorites\", "
                 "\"swipeOrder\": [\"numpad\", \"commands\", \"favorites\"]}, "
                 "\"2\": {\"startPage\": \"numpad\", \"swipeOrder\": [\"favorites\", \"commands\", \"numpad\"]},"
                 " \"3\": {\"startPage\": \"gestures\"}, \"4\": {\"startPage\": \"favorites\", \"numpadFirst\": true},"
                 " \"5\": {\"startPage\": \"\", \"numpadFirst\": true},"
                 " \"6\": {\"swipeOrder\": [\"commands\", \"commands\", \"numpad\"]},"
                 " \"7\": {\"swipeOrder\": [\"commands\", \"numpad\"]},"
                 " \"8\": {\"swipeOrder\": [\"commands\", \"numpad\", \"unknown\"]},"
                 " \"9\": {\"swipeOrder\": [\"commands\", \"numpad\", \"favorites\"]},"
                 " \"10\": {\"startPage\": \"activities\"},"
                 " \"%d\": {\"favoritesEnabled\": true}}}", RF_MAX_ACTIVITIES);
        write_file("/data/harmony/remote_slot1_map.json", map3);
        write_file("/data/harmony/remote_slot2_map.json", map3);
        uint8_t swipe_caps13 = g_remote_versions[0].caps13;
        uint8_t legacy_caps9 = g_remote_versions[1].caps9;
        uint32_t legacy_caps = g_remote_versions[1].caps;
        g_remote_versions[0].caps13 |= RF_CAP13_ACT_SWIPE_ORDER;
        g_remote_versions[1].caps9 |= RF_CAP9_ACT_PAGES;
        g_remote_versions[1].caps |= RF_CAP_ACT_UI_OPTS;
        g_config_version = 9;
        run_push();

        const frame_t *last_act = nth_type(1, RF_MSG_ACTIVITY_LIST_CHUNK, RF_MAX_ACTIVITIES - 1);
        CHECK(count_type(1, RF_MSG_ACTIVITY_LIST_CHUNK) == RF_MAX_ACTIVITIES &&
              last_act && last_act->p[0] == RF_MAX_ACTIVITIES - 1 && last_act->p[1] == RF_MAX_ACTIVITIES,
              "hub pushes RF_MAX_ACTIVITIES (32) activities and caps extra entries");
        char last_id[16];
        snprintf(last_id, sizeof(last_id), "%d", RF_MAX_ACTIVITIES);
        CHECK(act_flags_of(1, last_id) == RF_ACT_FLAG_FAVORITES_ENABLED,
              "hub pushes RF_MSG_ACT_FLAGS for the last activity");
        CHECK(act_flags_of(1, "1") == RF_ACT_START_FAVORITES && act_flags_of(1, "2") == RF_ACT_START_NUMPAD,
              "startPage favorites and numpad: their RF_ACT_START_* bits");
        CHECK(act_flags_of(1, "10") == RF_ACT_START_ACTIVITIES, "startPage activities: RF_ACT_START_ACTIVITIES");
        CHECK(act_flags_of(1, "4") == RF_ACT_START_FAVORITES,
              "startPage wins over the numpadFirst of a map saved before it");
        CHECK(act_flags_of(1, "3") == -1 && act_flags_of(1, "5") == -1,
              "an unknown or empty startPage is the commands: no flags to send");
        const frame_t *one = nth_type(1, RF_MSG_ACT_SWIPE_ORDER, 0);
        const frame_t *two = nth_type(1, RF_MSG_ACT_SWIPE_ORDER, 1);
        CHECK(count_type(1, RF_MSG_ACT_SWIPE_ORDER) == 2 && one && two,
              "send swipe orders only for activities with a valid custom permutation");
        CHECK(one && one->p[0] == 0 && one->p[1] == 0x21 &&
              two && two->p[0] == 1 && two->p[1] == 0x12,
              "the two activities carry distinct on-wire orders");
        CHECK(count_type(2, RF_MSG_ACT_SWIPE_ORDER) == 0 &&
              act_flags_of(2, "1") == RF_ACT_START_FAVORITES,
              "activity-pages capability alone still receives Opens on without a swipe order");
        g_remote_versions[0].caps13 = swipe_caps13;
        g_remote_versions[1].caps9 = legacy_caps9;
        g_remote_versions[1].caps = legacy_caps;

        /* slot 2 reporting max_activities = 16 receives only the first 16 activities */
        uint8_t caps9 = g_remote_versions[1].caps9;
        uint32_t caps = g_remote_versions[1].caps;
        g_remote_versions[1].max_activities = 16;
        g_remote_versions[1].caps9 |= RF_CAP9_ACT_PAGES;
        g_remote_versions[1].caps |= RF_CAP_ACT_DEVICES;
        g_config_version = 10;
        run_push();
        const frame_t *last_act2 = nth_type(2, RF_MSG_ACTIVITY_LIST_CHUNK, 15);
        CHECK(count_type(2, RF_MSG_ACTIVITY_LIST_CHUNK) == 16 &&
              last_act2 && last_act2->p[0] == 15 && last_act2->p[1] == 16,
              "remote reporting max_activities=16 receives only first 16 activities");
        const frame_t *even = nth_type(2, RF_MSG_ACT_PAGE, 0), *odd = nth_type(2, RF_MSG_ACT_PAGE, 1);
        static const uint8_t even_mask[4] = {0x55, 0x55, 0, 0}, odd_mask[4] = {0xAA, 0xAA, 0, 0};
        CHECK(even && odd && memcmp(&even->p[2], even_mask, 4) == 0 && memcmp(&odd->p[2], odd_mask, 4) == 0,
              "its activity pages name only those 16");
        const frame_t *last_dev2 = nth_type(2, RF_MSG_ACT_DEVICES_CHUNK, 15);
        CHECK(count_type(2, RF_MSG_ACT_DEVICES_CHUNK) == 16 && last_dev2 && last_dev2->p[0] == 15 && last_dev2->p[1] == 16,
              "and the devices of only those 16");
        g_remote_versions[1].max_activities = 0;
        g_remote_versions[1].caps9 = caps9;
        g_remote_versions[1].caps = caps;
    }

    /* fourth push: the kinds of the activities. Music goes out with an activity's options, for one the
       map does not list, and to a slot without a map; the older remote gets no such frame */
    {
        write_file("/data/harmony/config/activities.json",
                   "{\"activities\": [{\"id\": \"4\", \"name\": \"Radio\", \"type\": \"ListenToMusic\", \"deviceIds\": []},"
                   " {\"id\": \"1\", \"name\": \"Watch TV\", \"type\": \"WatchTV\", \"deviceIds\": []},"
                   " {\"id\": \"2\", \"name\": \"Vinyl\", \"type\": \"ListenToMusic\", \"deviceIds\": []},"
                   " {\"id\": \"3\", \"name\": \"Player\", \"type\": \"ListenToMusic\", \"deviceIds\": []}]}");
        static const char map4[] = "{\"activities\": {\"1\": {\"numpadDisabled\": true}, \"2\": {\"numpadDisabled\": true}}}";
        write_file("/data/harmony/remote_slot1_map.json", map4);
        write_file("/data/harmony/remote_slot2_map.json", map4);
        g_config_version = 10;
        run_push();
        CHECK(act_flags_of(1, "1") == RF_ACT_FLAG_NUMPAD_DISABLED, "an activity for watching: its options only");
        CHECK(act_flags_of(1, "2") == (RF_ACT_FLAG_NUMPAD_DISABLED | RF_ACT_FLAG_MUSIC), "music goes with the activity's options");
        CHECK(act_flags_of(1, "3") == RF_ACT_FLAG_MUSIC, "music that the slot's map does not list");
        CHECK(act_flags_of(1, "4") == RF_ACT_FLAG_MUSIC, "music that is the first activity");
        CHECK(act_flags_of(1, "-1") == -1, "Off has no kind");
        CHECK(count_type(2, RF_MSG_ACT_FLAGS) == 0, "older remote: no kinds");

        unlink("/data/harmony/remote_slot1_map.json");
        g_config_version = 11;
        run_push();
        CHECK(act_flags_of(1, "2") == RF_ACT_FLAG_MUSIC && act_flags_of(1, "3") == RF_ACT_FLAG_MUSIC && act_flags_of(1, "1") == -1,
              "a slot without a map still learns what is music");
    }

    /* pages of the user: in the activities' order; one without a page, or with a fifth, is on the first */
    {
        write_file("/data/harmony/config/activities.json",
                   "{\"activities\": [{\"id\": \"1\", \"name\": \"A\"}, {\"id\": \"2\", \"name\": \"B\", \"page\": \"TV\"},"
                   " {\"id\": \"3\", \"name\": \"C\", \"page\": \"Theater\"}, {\"id\": \"4\", \"name\": \"D\", \"page\": \"TV\"},"
                   " {\"id\": \"5\", \"name\": \"E\", \"page\": \"Sofa evening room x\"}, {\"id\": \"6\", \"name\": \"F\", \"page\": \"Four\"},"
                   " {\"id\": \"7\", \"name\": \"G\", \"page\": \"Five\"}, {\"id\": \"8\", \"name\": \"H\", \"page\": 3}]}");
        g_remote_versions[0].caps9 |= RF_CAP9_ACT_PAGES;
        g_config_version = 12;
        run_push();
        static const struct { const char *name; uint32_t activities; } want[] = {
            { "TV", 0x01 | 0x02 | 0x08 | 0x40 | 0x80 }, { "Theater", 0x04 }, { "Sofa evening room x", 0x10 }, { "Four", 0x20 },
        };
        CHECK(count_type(1, RF_MSG_ACT_PAGE) == 4, "four pages go out");
        for (int i = 0; i < 4; i++) {
            const frame_t *pg = nth_type(1, RF_MSG_ACT_PAGE, i);
            CHECK(pg && pg->p[0] == i && pg->p[1] == 4 && strncmp((const char *)&pg->p[6], want[i].name, 19) == 0 &&
                  (pg->p[2] | (uint32_t)pg->p[3] << 8 | (uint32_t)pg->p[4] << 16 | (uint32_t)pg->p[5] << 24) == want[i].activities,
                  "a page with its name and its activities");
        }
        CHECK(count_type(2, RF_MSG_ACT_PAGE) == 0, "a remote that does not know pages gets none");

        write_file("/data/harmony/config/activities.json", "{\"activities\": [{\"id\": \"1\", \"name\": \"A\"}, {\"id\": \"2\", \"name\": \"B\", \"page\": \"\"}]}");
        g_config_version = 13;
        run_push();
        CHECK(count_type(1, RF_MSG_ACT_PAGE) == 0, "no names, no pages");
    }

    /* the app an activity opens with (startApp): by the activity's place in the list */
    {
        write_file("/data/harmony/config/activities.json", "{\"activities\": [{\"id\": \"7\", \"name\": \"A\"}, {\"id\": \"10\", \"name\": \"B\"},"
                   " {\"id\": \"8\", \"name\": \"C\"}, {\"id\": \"9\", \"name\": \"D\"}, {\"id\": \"11\", \"name\": \"E\"}, {\"id\": \"12\", \"name\": \"F\"}]}");
        static const char map[] = "{\"activities\": {\"-1\": {\"startApp\": \"off\"}, \"10\": {\"startApp\": \"roon\", \"startPage\": \"numpad\"},"
                                  " \"8\": {\"startApp\": \"Bad/Id\"}, \"9\": {\"startApp\": \"a-name-of-16-lett\"}, \"11\": {\"startApp\": 5},"
                                  " \"12\": {\"startApp\": \"sixteen-letters1\"}}}";
        write_file("/data/harmony/remote_slot1_map.json", map);
        write_file("/data/harmony/remote_slot2_map.json", map);
        g_config_version = 14;
        run_push();
        CHECK(count_type(1, RF_MSG_ACT_APP) == 0, "a remote that does not know them gets no apps");
        g_remote_versions[0].caps9 |= RF_CAP9_ACT_APPS;
        g_config_version = 15;
        run_push();
        const frame_t *a = nth_type(1, RF_MSG_ACT_APP, 0), *b = nth_type(1, RF_MSG_ACT_APP, 1);
        static const uint8_t roon[17] = { 1, 'r', 'o', 'o', 'n' }, longest[18] = "\5sixteen-letters1";
        CHECK(count_type(1, RF_MSG_ACT_APP) == 2, "one frame for each activity with a valid id, none for Off");
        CHECK(a && memcmp(a->p, roon, 17) == 0, "the second activity opens with roon");
        CHECK(b && memcmp(b->p, longest, 17) == 0, "an id of 16 letters is whole");
        CHECK(act_flags_of(1, "10") == RF_ACT_START_NUMPAD, "beside the page it opens on");
        CHECK(count_type(2, RF_MSG_ACT_APP) == 0, "the older remote gets none");
    }

    /* touch keys: the fallback entry, an activity's own layer and a named one, a slot without a map */
    {
        write_file("/data/harmony/config/activities.json", "{\"activities\": [{\"id\": \"7\", \"name\": \"A\"}, {\"id\": \"10\", \"name\": \"B\"}]}");
        write_file("/data/harmony/remote_slot1_map.json",
                   "{\"activities\": {\"default\": {\"Star\": {\"action\": \"open_page\", \"page\": \"menu\"}}, \"7\": {}},"
                   " \"layers\": {\"10\": {\"Star\": {\"action\": \"open_page\", \"page\": \"numpad\"}},"
                   " \"night\": {\"Home\": {\"action\": \"open_page\", \"page\": \"devices\"}}}}");
        g_remote_versions[0].caps13 = RF_CAP13_TOUCH_KEYS;
        g_config_version = 16;
        run_push();
        const uint8_t star = RF_TOUCH_KEY_STAR, home = RF_TOUCH_KEY_HOME;
        CHECK(touch_bind(1, RF_TOUCH_CTX_OFF, star) == RF_TK_PAGE, "the \"default\" entry is the fallback, as for the Hub's key lookup");
        CHECK(touch_bind(1, 1, star | RF_TOUCH_FLAG_HUB) == RF_TK_HUB && touch_bind(1, 0, star | RF_TOUCH_FLAG_HUB) == -1,
              "a key of an activity's own layer goes to the Hub in that activity, without an entry of its own");
        CHECK(touch_bind(1, 0, home | RF_TOUCH_FLAG_HUB) == RF_TK_HUB && touch_bind(1, 1, home | RF_TOUCH_FLAG_HUB) == RF_TK_HUB,
              "a key of a named layer goes to the Hub in every activity");
        CHECK(touch_bind(1, RF_TOUCH_CTX_OFF, home | RF_TOUCH_FLAG_HUB) == -1, "and not with no activity running");
        CHECK(count_type(2, RF_MSG_TOUCH_KEY_BIND) == 0, "a remote that does not know them gets none");
        unlink("/data/harmony/remote_slot1_map.json");
        rf_keymap_invalidate_map(1);
        g_config_version = 17;
        run_push();
        CHECK(count_type(1, RF_MSG_TOUCH_KEY_BIND) == 2, "without a map begin and commit clear the bindings");
        g_remote_versions[0].caps13 = 0;
    }
    /* the groups of the device list: by the devices' places in the remote's own list */
    {
        static char devs26[2048];
        size_t dl = (size_t)snprintf(devs26, sizeof(devs26), "{\"devices\": [");
        for (int i = 0; i < 26; i++)
            dl += (size_t)snprintf(devs26 + dl, sizeof(devs26) - dl, "%s{\"id\": \"%d\", \"name\": \"Dev%d\", \"commands\": []}",
                                   i ? "," : "", 100 + i, i);
        snprintf(devs26 + dl, sizeof(devs26) - dl, "]}");
        write_file("/data/harmony/config/devices.json", devs26);
        write_file("/data/harmony/remote_slot1_map.json",
                   "{\"deviceOrder\": [\"101\"], \"activities\": {}, \"devices\": {},"
                   " \"deviceGroups\": [{\"name\": \"Lights\", \"icon\": \"bulb_on.png\", \"devices\": [\"125\", \"100\", \"9\"]},"
                   " {\"name\": \"Nobody\", \"devices\": []}, {\"name\": \"\", \"devices\": [\"101\"]}, 5,"
                   " {\"name\": \"Eighteen letters..and more\", \"devices\": [\"101\"]}]}");
        g_config_version = 18;
        run_push();
        CHECK(count_type(1, RF_MSG_DEV_GROUP) == 0, "a remote that does not know them gets no groups");
        g_remote_versions[0].caps13 = RF_CAP13_DEV_GROUPS;
        g_config_version = 19;
        run_push();
        const frame_t *a = nth_type(1, RF_MSG_DEV_GROUP, 0), *b = nth_type(1, RF_MSG_DEV_GROUP, 1);
        CHECK(count_type(1, RF_MSG_DEV_GROUP) == 2 && count_type(2, RF_MSG_DEV_GROUP) == 0,
              "one frame for each group with a name and a device, only to the remote that takes them");
        static const uint8_t lights_devs[5] = { 0, 0x02, 0, 0, 0x02 }, last_devs[5] = { 2, 0x01, 0, 0, 0 };
        const uint16_t bulb = lookup_stock_icon_id("bulb_on.png");
        CHECK(a && memcmp(a->p, lights_devs, 5) == 0 && strcmp((const char *)&a->p[7], "Lights") == 0,
              "the devices by their places in the remote's own order (101 first), an unknown one left out");
        CHECK(bulb && a && (a->p[5] | a->p[6] << 8) == bulb, "with the stock icon chosen");
        CHECK(b && memcmp(b->p, last_devs, 7 - 2) == 0 && !b->p[5] && !b->p[6] && memcmp(&b->p[7], "Eighteen letters..", 18) == 0,
              "a name of 18 bytes fills the frame, no icon is 0");
        /* another remote's groups are its own */
        g_remote_versions[1].caps13 = RF_CAP13_DEV_GROUPS;
        write_file("/data/harmony/remote_slot2_map.json", "{\"deviceGroups\": [{\"name\": \"Bed\", \"devices\": [\"101\"]}]}");
        g_config_version = 20;
        run_push();
        a = nth_type(2, RF_MSG_DEV_GROUP, 0);
        CHECK(count_type(1, RF_MSG_DEV_GROUP) == 2 && count_type(2, RF_MSG_DEV_GROUP) == 1 && a &&
              strcmp((const char *)&a->p[7], "Bed") == 0, "each remote gets its own groups");
        g_remote_versions[1].caps13 = 0;
        unlink("/data/harmony/remote_slot1_map.json");
        unlink("/data/harmony/remote_slot2_map.json");
        g_config_version = 21;
        run_push();
        CHECK(count_type(1, RF_MSG_DEV_GROUP) == 0, "no map, no groups");
    }
    /* what one remote hides: gone from its lists, the others' places follow */
    {
        write_file("/data/harmony/config/activities.json",
                   "{\"activities\": [{\"id\": \"7\", \"name\": \"Watch\", \"page\": \"Day\", \"deviceIds\": [\"100\", \"102\"]},"
                   " {\"id\": \"10\", \"name\": \"Listen\", \"page\": \"Night\", \"deviceIds\": [\"100\", \"101\", \"102\"]}]}");
        write_file("/data/harmony/remote_slot1_map.json",
                   "{\"hiddenDevices\": [\"101\"], \"hiddenActivities\": [\"7\"],"
                   " \"deviceGroups\": [{\"name\": \"Lights\", \"devices\": [\"101\", \"102\"]}],"
                   " \"activities\": {\"7\": {\"startApp\": \"roon\", \"screen_buttons\": [{\"label\": \"A\", \"deviceId\": \"100\","
                   " \"command\": \"X\"}]}, \"10\": {\"startApp\": \"weather\"}}}");
        rf_keymap_invalidate_map(1);
        g_config_version = 22;
        run_push();
        const frame_t *act = nth_type(1, RF_MSG_ACTIVITY_LIST_CHUNK, 0), *dev = nth_type(1, RF_MSG_DEVICE_LIST_CHUNK, 1);
        const frame_t *act2 = nth_type(1, RF_MSG_ACTIVITY_LIST_CHUNK, 1);
        CHECK(count_type(1, RF_MSG_ACTIVITY_LIST_CHUNK) == 2 && act && act->p[0] == 0 && act->p[1] == 2 && act->p[3] == '1' &&
              act->p[4] == '0' && act2 && act2->p[0] == 1 && act2->p[3] == '7', "a hidden activity comes after the others");
        int flagged = 0, other = 0;
        for (int i = 0; i < count_type(1, RF_MSG_ACT_FLAGS); i++) {
            const frame_t *fl = nth_type(1, RF_MSG_ACT_FLAGS, i);
            if (!(fl->p[12] & RF_ACT_FLAG_HIDDEN)) continue;
            if (strcmp((const char *)fl->p, "7") == 0) flagged++;
            else other++;
        }
        CHECK(flagged == 1 && other == 0, "with the flag that keeps it out of the list, the others without");
        CHECK(count_type(1, RF_MSG_DEVICE_LIST_CHUNK) == 25 && dev && dev->p[1] == 25, "a hidden device neither");
        const frame_t *dev2 = nth_type(2, RF_MSG_DEVICE_LIST_CHUNK, 1);
        CHECK(count_type(2, RF_MSG_ACTIVITY_LIST_CHUNK) == 2 && dev2 && memcmp(&dev2->p[3], "101", 3) == 0,
              "the other remote has both activities and that device");
        const frame_t *in = nth_type(1, RF_MSG_ACT_DEVICES_CHUNK, 0);
        CHECK(count_type(1, RF_MSG_ACT_DEVICES_CHUNK) == 2 && in && in->p[0] == 0 && in->p[1] == 2 && in->p[2] == 2 && in->p[3] == 0 && in->p[4] == 1,
              "the activity's devices by their new places, the hidden one not among them");
        const frame_t *app = nth_type(1, RF_MSG_ACT_APP, 0);
        CHECK(count_type(1, RF_MSG_ACT_APP) == 2 && app && app->p[0] == 0 && strcmp((const char *)&app->p[1], "weather") == 0,
              "its app is that of its own activity");
        const frame_t *page = nth_type(1, RF_MSG_ACT_PAGE, 0);
        CHECK(count_type(1, RF_MSG_ACT_PAGE) == 1 && page && page->p[2] == 1 && strcmp((const char *)&page->p[6], "Night") == 0,
              "a page with only hidden activities is no page");
        const frame_t *g = nth_type(1, RF_MSG_DEV_GROUP, 0);
        CHECK(count_type(1, RF_MSG_DEV_GROUP) == 1 && g && g->p[1] == 0x02 && !g->p[2], "a group keeps the devices that are shown");

        /* a remote that does not know the flag gets no hidden activity: it would list it */
        g_remote_versions[0].caps13 = 0;
        g_config_version = 25;
        run_push();
        act = nth_type(1, RF_MSG_ACTIVITY_LIST_CHUNK, 0);
        CHECK(count_type(1, RF_MSG_ACTIVITY_LIST_CHUNK) == 1 && act && act->p[1] == 1 && act->p[3] == '1' &&
              count_type(1, RF_MSG_ACT_APP) == 1, "an older remote does not get it at all");
        g_remote_versions[0].caps13 = RF_CAP13_DEV_GROUPS;

        /* room for one: the one its list shows */
        g_remote_versions[0].max_activities = 1;
        g_config_version = 26;
        run_push();
        act = nth_type(1, RF_MSG_ACTIVITY_LIST_CHUNK, 0);
        CHECK(count_type(1, RF_MSG_ACTIVITY_LIST_CHUNK) == 1 && act && act->p[1] == 1 && act->p[3] == '1',
              "a remote with room for one gets the one it shows");
        g_remote_versions[0].max_activities = 0;

        /* the lists of a push are cut at their limits: what every remote hides takes no place in them */
        static char many[8192];
        size_t n = (size_t)snprintf(many, sizeof(many), "{\"devices\": [");
        for (int i = 0; i < RF_MAX_DEVICES + 1; i++)
            n += (size_t)snprintf(many + n, sizeof(many) - n, "%s{\"id\": \"%d\", \"name\": \"Dev%d\", \"commands\": []}",
                                  i ? "," : "", 100 + i, i);
        snprintf(many + n, sizeof(many) - n, "]}");
        write_file("/data/harmony/config/devices.json", many);
        g_config_version = 23;
        run_push();
        const int with_one = count_type(1, RF_MSG_DEVICE_LIST_CHUNK);
        n = (size_t)snprintf(many, sizeof(many), "{\"activities\": [");
        for (int i = 0; i < RF_MAX_ACTIVITIES + 1; i++)
            n += (size_t)snprintf(many + n, sizeof(many) - n, "%s{\"id\": \"%d\", \"name\": \"Act%d\"}", i ? "," : "", 200 + i, i);
        snprintf(many + n, sizeof(many) - n, "]}");
        write_file("/data/harmony/config/activities.json", many);
        static const char both[] = "{\"hiddenDevices\": [\"101\"], \"hiddenActivities\": [\"200\"]}";
        write_file("/data/harmony/remote_slot1_map.json", both);
        write_file("/data/harmony/remote_slot2_map.json", both);
        /* a slot with a USB dongle has no lists, so it does not count as a remote that shows them */
        g_paired_remotes[2].slot = 3;
        g_paired_remotes[2].active = true;
        g_paired_remotes[2].model = REMOTE_MODEL_USB_DONGLE;
        rf_keymap_invalidate_map(1);
        g_config_version = 24;
        run_push();
        memset(&g_paired_remotes[2], 0, sizeof(g_paired_remotes[2]));
        const frame_t *first = nth_type(1, RF_MSG_ACTIVITY_LIST_CHUNK, 0), *last = nth_type(1, RF_MSG_ACTIVITY_LIST_CHUNK, RF_MAX_ACTIVITIES - 1);
        CHECK(first && memcmp(&first->p[3], "201", 3) == 0 && last && memcmp(&last->p[3], "232", 3) == 0,
              "an activity every remote hides leaves its place too");
        const frame_t *step = nth_type(1, RF_MSG_STEP_LIST_CHUNK, 0);
        CHECK(step && memcmp(&step->p[3], "201", 3) == 0, "its steps come last too: the list of them is cut");
        CHECK(with_one == RF_MAX_DEVICES - 1 && count_type(1, RF_MSG_DEVICE_LIST_CHUNK) == RF_MAX_DEVICES,
              "a device every remote hides leaves its place to the next");
        /* 17 groups: 16 are sent */
        n = (size_t)snprintf(many, sizeof(many), "{\"deviceGroups\": [");
        for (int i = 0; i < RF_DEV_GROUPS_MAX + 1; i++)
            n += (size_t)snprintf(many + n, sizeof(many) - n, "%s{\"name\": \"G%d\", \"devices\": [%d]}",
                                  i ? "," : "", i, 100 + i);
        snprintf(many + n, sizeof(many) - n, "]}");
        write_file("/data/harmony/remote_slot1_map.json", many);
        rf_keymap_invalidate_map(1);
        g_config_version = 27;
        run_push();
        const frame_t *g16 = nth_type(1, RF_MSG_DEV_GROUP, RF_DEV_GROUPS_MAX - 1);
        CHECK(count_type(1, RF_MSG_DEV_GROUP) == RF_DEV_GROUPS_MAX && g16 && g16->p[0] == RF_DEV_GROUPS_MAX - 1,
              "no more groups than a remote keeps");
        unlink("/data/harmony/remote_slot1_map.json");
        unlink("/data/harmony/remote_slot2_map.json");
    }

    if (s_fail) {
        printf("[-] test_rf_push_ui_opts: FAILED\n");
        return 1;
    }
    printf("[+] test_rf_push_ui_opts: all checks passed\n");
    return 0;
}
