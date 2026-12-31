#define _GNU_SOURCE
#include <assert.h>
#include <glob.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../payload/source/cJSON.h"
#include "../payload/source/cmd_class.h"
#include "../payload/source/config_sanitize.h"
#include "../payload/source/device_command.h"
#include "../payload/source/hub_events.h"
#include "../payload/source/hw_action.h"
#include "../payload/source/hw_macro.h"
#include "../payload/source/net_action.h"
#include "../payload/source/net_device.h"
#include "../payload/source/orchestrator.h"
#include "../payload/source/plugin_ipc.h"
#include "../payload/source/plugin_mgr.h"
#include "../payload/source/resource_cache.h"
#include "../payload/source/sequence_store.h"

int g_log_level = 3;
extern int g_dry_run;
__thread ha_send_ctx_t *g_ha_ctx = NULL;
__thread int g_macro_step = 0;
__thread int g_timed_hold = 0;
void hw_ir_hold_next_press_for(uint32_t ms) { (void)ms; }
uint32_t hw_last_send_wait_ms(void) { return 0; }
int plugin_mgr_output_plugin_state(const char *plugin_id) { (void)plugin_id; return 0; }

typedef struct {
    char dev[32];
    char cmd[32];
    char action[16];
} disp_ev_t;

static disp_ev_t s_events[64];
static int s_ev_count = 0;
static pthread_mutex_t s_ev_lock = PTHREAD_MUTEX_INITIALIZER;
static int s_listener_calls = 0;

static void on_seq_change(void) { s_listener_calls++; }

static void record_ev(const char *dev, const char *cmd, const char *act) {
    pthread_mutex_lock(&s_ev_lock);
    if (s_ev_count < 64) {
        snprintf(s_events[s_ev_count].dev, sizeof(s_events[0].dev), "%s", dev ? dev : "");
        snprintf(s_events[s_ev_count].cmd, sizeof(s_events[0].cmd), "%s", cmd ? cmd : "");
        snprintf(s_events[s_ev_count].action, sizeof(s_events[0].action), "%s", act ? act : "");
        s_ev_count++;
    }
    pthread_mutex_unlock(&s_ev_lock);
}

static cJSON *s_devs = NULL;
static char s_snap_handle;

orch_state_t orch_get_state(void) { return ORCH_STATE_RUNNING; }
const char *orch_get_current_activity(void) { return "1"; }
int orch_activity_uses(const char *a, const char *d) { (void)a; (void)d; return 1; }
void hub_events_emit(hub_event_type_t type, cJSON *payload) { (void)type; cJSON_Delete(payload); }
int device_state_report(const cJSON *obj, int sender, cJSON **answer) {
    (void)obj; (void)sender; if (answer) *answer = NULL; return 200;
}
cmd_value_result_t plugin_mgr_control_value(const char *p, const char *k, const cJSON *v, const cJSON *b, int s, cmd_control_value_t *o) {
    (void)b;
    (void)p; (void)k; (void)v; (void)s; (void)o; return CMD_VALUE_PLAIN;
}
int plugin_mgr_is_on_demand(const char *p) { (void)p; return 0; }
int plugin_mgr_send_on_demand(const char *p, const char *j, plugin_drop_fn d, const char *r, unsigned q) {
    (void)p; (void)j; (void)d; (void)r; (void)q; return -1;
}

const cJSON *get_device_list_acquire(struct cfg_snap **snap) {
    *snap = (struct cfg_snap *)&s_snap_handle;
    return s_devs;
}
void release_device_list(struct cfg_snap **snap) { *snap = NULL; }
cJSON *get_device_list_cached(void) { return cJSON_Duplicate(s_devs, 1); }

int ir_i2s_send_pronto(const char *p, int r, int m) { (void)p; (void)r; (void)m; return 0; }
int ir_i2s_send_pronto_async(const char *p, int r, int m) { (void)p; (void)r; (void)m; return 0; }
int ir_i2s_send_nec(uint32_t c, int r, int m) { (void)c; (void)r; (void)m; return 0; }
int ir_i2s_send_raw(const uint16_t *t, int n, int f, int r, int m) { (void)t; (void)n; (void)f; (void)r; (void)m; return 0; }
int bt_cmd_send_to(const char *b, const char *c) { (void)b; (void)c; return 0; }
int bt_cmd_release_to(const char *b) { (void)b; return 0; }
int bt_send_raw_to(const char *b, const char *c) { (void)b; (void)c; return 0; }
int bt_host_connected_to(const char *b) { (void)b; return 1; }
int ha_send_command(const cJSON *d, const cJSON *c, int a, int v) { (void)d; (void)c; (void)a; (void)v; return 0; }
int ha_is_device(const cJSON *d) { (void)d; return 0; }
void ha_send_done(const ha_send_ctx_t *ctx, int ok, int code, const char *err) { (void)ctx; (void)ok; (void)code; (void)err; }
int net_action_send(const cJSON *dev, const cJSON *cmd, const char *dev_id, const char *dev_name,
                    const char *cmd_name, int btn_action, key_trace_t *trace) {
    (void)dev; (void)cmd; (void)dev_id; (void)dev_name; (void)cmd_name; (void)btn_action; (void)trace;
    return 0;
}
int plugin_mgr_send_command(const char *p, const char *j) { (void)p; (void)j; return 0; }
int hub_mqtt_publish_raw(const char *t, const char *m) { (void)t; (void)m; return 0; }
int hub_mqtt_broker_has_login(void) { return 0; }
int hub_cmd_send_device_event(const char *d, const char *c, const char *a) { (void)d; (void)c; (void)a; return 0; }
void key_latency_record_send(const char *k) { (void)k; }
void hw_plugin_last_req_id(char *out, size_t len) { if (out && len) out[0] = '\0'; }

/* Intercept hw_device_command_send_ref directly by wrapping via link flag or stubbing in test binary */
int __wrap_hw_device_command_send_ref(const char *dev_id, int is_fav, const char *cmd_id,
                                      const char *cmd_name, const char *transport, const char *plugin,
                                      int btn_action, double value) {
    (void)is_fav; (void)cmd_id; (void)transport; (void)plugin; (void)value;
    record_ev(dev_id, cmd_name, btn_action == HW_BTN_ACTION_TAP ? "tap"
                              : btn_action == HW_BTN_ACTION_PRESS ? "press"
                              : btn_action == HW_BTN_ACTION_RELEASE ? "release" : "hold");
    return cmd_name && strcmp(cmd_name, "Broken") == 0 ? -1 : 0;
}

static void test_validation(void) {
    char err[192] = {0};
    cJSON *norm = NULL;

    /* Reject nested macro by transport */
    cJSON *bad_macro_tr = cJSON_Parse(
        "{\"name\":\"Bad\",\"steps\":[{\"type\":\"command\",\"deviceId\":\"tv\",\"command\":\"MyMacro\",\"transport\":\"macro\"}]}");
    assert(sequence_store_validate(bad_macro_tr, s_devs, &norm, err, sizeof(err)) != 0);
    assert(strstr(err, "macro") != NULL);
    cJSON_Delete(bad_macro_tr);

    /* Reject nested macro detected via device command definition */
    cJSON *bad_macro_ref = cJSON_Parse(
        "{\"name\":\"Bad2\",\"steps\":[{\"type\":\"command\",\"deviceId\":\"tv\",\"command\":\"MyMacro\"}]}");
    assert(sequence_store_validate(bad_macro_ref, s_devs, &norm, err, sizeof(err)) != 0);
    assert(strstr(err, "macro") != NULL);
    cJSON_Delete(bad_macro_ref);

    /* Reject missing device */
    cJSON *bad_dev = cJSON_Parse(
        "{\"name\":\"BadDev\",\"steps\":[{\"type\":\"command\",\"deviceId\":\"nope\",\"command\":\"Mute\"}]}");
    assert(sequence_store_validate(bad_dev, s_devs, &norm, err, sizeof(err)) != 0);
    assert(strstr(err, "not found") != NULL);
    cJSON_Delete(bad_dev);

    /* Reject missing command */
    cJSON *bad_cmd = cJSON_Parse(
        "{\"name\":\"BadCmd\",\"steps\":[{\"type\":\"command\",\"deviceId\":\"tv\",\"command\":\"DoesNotExist\"}]}");
    assert(sequence_store_validate(bad_cmd, s_devs, &norm, err, sizeof(err)) != 0);
    assert(strstr(err, "not found") != NULL);
    cJSON_Delete(bad_cmd);

    /* Reject delay > 60000 ms */
    cJSON *bad_delay = cJSON_Parse(
        "{\"name\":\"BadDelay\",\"steps\":[{\"type\":\"delay\",\"delay\":60001}]}");
    assert(sequence_store_validate(bad_delay, s_devs, &norm, err, sizeof(err)) != 0);
    cJSON_Delete(bad_delay);

    /* Reject > 32 steps */
    cJSON *too_many = cJSON_CreateObject();
    cJSON_AddStringToObject(too_many, "name", "TooMany");
    cJSON *arr = cJSON_AddArrayToObject(too_many, "steps");
    for (int i = 0; i < 33; i++) {
        cJSON *s = cJSON_CreateObject();
        cJSON_AddStringToObject(s, "type", "delay");
        cJSON_AddNumberToObject(s, "delay", 10);
        cJSON_AddItemToArray(arr, s);
    }
    assert(sequence_store_validate(too_many, s_devs, &norm, err, sizeof(err)) != 0);
    assert(strstr(err, "32") != NULL);
    cJSON_Delete(too_many);

    /* Accept valid multi-device sequence */
    cJSON *ok = cJSON_Parse(
        "{\"name\":\"Movie\",\"steps\":["
        "  {\"type\":\"command\",\"deviceId\":\"tv\",\"command\":\"Mute\",\"holdMs\":0},"
        "  {\"type\":\"delay\",\"delay\":20},"
        "  {\"type\":\"command\",\"deviceId\":\"amp\",\"command\":\"VolDown\",\"holdMs\":0}"
        "]}");
    assert(sequence_store_validate(ok, s_devs, &norm, err, sizeof(err)) == 0);
    assert(norm != NULL);
    cJSON_Delete(norm);
    cJSON_Delete(ok);
}

static char *read_text(const char *path) {
    FILE *f = fopen(path, "r");
    assert(f != NULL);
    char *buf = calloc(1, 65536);
    assert(buf && fread(buf, 1, 65535, f) > 0);
    fclose(f);
    return buf;
}

static void run_steps(const char *steps, const char *id) {
    char body[600], err[192] = {0};
    snprintf(body, sizeof(body), "{\"id\":\"%s\",\"name\":\"Run\",\"steps\":[%s]}", id, steps);
    cJSON *s = cJSON_Parse(body);
    assert(s && sequence_store_save(s, s_devs, NULL, 0, NULL, err, sizeof(err)) == 0);
    cJSON_Delete(s);
    assert(sequence_store_run(id, err, sizeof(err)) == 0);
}

static int is_ev(int i, const char *dev, const char *cmd, const char *action) {
    return i < s_ev_count && strcmp(s_events[i].dev, dev) == 0 && strcmp(s_events[i].cmd, cmd) == 0 &&
           strcmp(s_events[i].action, action) == 0;
}

/* The hold of a step reaches the runner with its limit, and is always let go */
static void test_run_hold_and_stop(const char *dir) {
    static const char HELD[] = "{\"type\":\"command\",\"deviceId\":\"tv\",\"command\":\"Mute\",\"holdMs\":1500},"
                               "{\"type\":\"command\",\"deviceId\":\"amp\",\"command\":\"VolDown\"}";
    char path[256], err[192];
    snprintf(path, sizeof(path), "%s/run.json", dir);
    sequence_store_set_path(path);

    s_ev_count = 0;
    run_steps(HELD, "held");
    hw_macro_tick();
    usleep(100 * 1000);
    hw_macro_tick();
    assert(is_ev(0, "tv", "Mute", "press"));
    for (int i = 1; i < s_ev_count; i++) assert(is_ev(i, "tv", "Mute", "hold")); /* still down after 100 ms */
    usleep(1450 * 1000);
    for (int i = 0; i < 4; i++) hw_macro_tick();
    assert(is_ev(s_ev_count - 2, "tv", "Mute", "release") && is_ev(s_ev_count - 1, "amp", "VolDown", "tap"));
    assert(hw_macro_active_count() == 0);

    /* started again during the hold: the first press is released */
    run_steps(HELD, "held");
    hw_macro_tick();
    s_ev_count = 0;
    assert(sequence_store_run("held", err, sizeof(err)) == 0);
    assert(s_ev_count == 1 && is_ev(0, "tv", "Mute", "release") && hw_macro_active_count() == 1);
    /* cancelled during the hold */
    hw_macro_tick();
    s_ev_count = 0;
    hw_macro_cancel_all();
    assert(s_ev_count == 1 && is_ev(0, "tv", "Mute", "release") && hw_macro_active_count() == 0);
    /* a device of a later step goes: the sequence stops; another device's removal does not matter */
    assert(sequence_store_run("held", err, sizeof(err)) == 0);
    hw_macro_tick();
    s_ev_count = 0;
    hw_macro_cancel_device("other");
    assert(s_ev_count == 0 && hw_macro_active_count() == 1);
    hw_macro_cancel_device("amp");
    assert(s_ev_count == 1 && is_ev(0, "tv", "Mute", "release") && hw_macro_active_count() == 0);

    /* the limits of a hold, in a save and in a file written by hand */
    cJSON *s = cJSON_Parse("{\"name\":\"H\",\"steps\":[{\"type\":\"command\",\"deviceId\":\"tv\",\"command\":\"Mute\",\"holdMs\":10001}]}");
    assert(sequence_store_validate(s, s_devs, NULL, err, sizeof(err)) != 0 && strstr(err, "holdMs"));
    hw_macro_step_t st[2];
    assert(sequence_store_parse_steps(s, st, 2) == 1 && st[0].hold_ms == 10000);
    cJSON_Delete(s);

    /* "Stop if this step fails", and without it the next step still goes out */
    s_ev_count = 0;
    run_steps("{\"type\":\"command\",\"deviceId\":\"tv\",\"command\":\"Broken\",\"stopOnError\":true},"
              "{\"type\":\"command\",\"deviceId\":\"amp\",\"command\":\"VolDown\"}", "stops");
    for (int i = 0; i < 4; i++) hw_macro_tick();
    assert(s_ev_count == 1 && is_ev(0, "tv", "Broken", "tap") && hw_macro_active_count() == 0);
    s_ev_count = 0;
    run_steps("{\"type\":\"command\",\"deviceId\":\"tv\",\"command\":\"Broken\"},"
              "{\"type\":\"command\",\"deviceId\":\"amp\",\"command\":\"VolDown\"}", "goes_on");
    for (int i = 0; i < 4; i++) hw_macro_tick();
    assert(s_ev_count == 2 && is_ev(1, "amp", "VolDown", "tap"));
}

/* A file that cannot be read is never replaced: a damaged one is kept aside, any other refuses the save */
static void test_unreadable_file(const char *dir) {
    static const char CUT[] = "{\"version\":1,\"sequences\":[{\"id\":\"seq_1\",\"name\":\"Mov";
    char path[256], err[192] = {0};
    snprintf(path, sizeof(path), "%s/cut.json", dir);
    FILE *f = fopen(path, "w");
    assert(f != NULL);
    fputs(CUT, f);
    fclose(f);
    sequence_store_set_path(path);
    cJSON *s = cJSON_Parse("{\"name\":\"New\",\"steps\":[{\"type\":\"delay\",\"delay\":0}]}");
    assert(sequence_store_save(s, s_devs, NULL, 0, NULL, err, sizeof(err)) == 0);
    char pattern[300];
    snprintf(pattern, sizeof(pattern), "%s.corrupt-*", path);
    glob_t g;
    assert(glob(pattern, 0, NULL, &g) == 0 && g.gl_pathc == 1);
    char *kept = read_text(g.gl_pathv[0]);
    assert(strcmp(kept, CUT) == 0);
    free(kept);
    globfree(&g);

    snprintf(path, sizeof(path), "%s/folder.json", dir); /* opens, but no read works */
    assert(mkdir(path, 0755) == 0);
    sequence_store_set_path(path);
    assert(sequence_store_save(s, s_devs, NULL, 0, NULL, err, sizeof(err)) == -3 && strstr(err, "could not be read"));
    assert(sequence_store_list_copy() == NULL);
    int rc = sequence_store_run("seq_1", err, sizeof(err)); /* not "not found" */
    assert(rc == -4 && sequence_store_run_status(rc) == 500 && strstr(err, "could not be read"));

    /* A file just under 256 KB: one more sequence does not fit, and the file stays as it was */
    snprintf(path, sizeof(path), "%s/large.json", dir);
    f = fopen(path, "w");
    assert(f != NULL);
    fputs("{\"version\":1,\"pad\":\"", f);
    for (int i = 0; i < SEQUENCE_FILE_MAX_BYTES - 60; i++) fputc('x', f);
    fputs("\",\"sequences\":[]}", f);
    fclose(f);
    char *before = read_text(path);
    assert(strlen(before) < SEQUENCE_FILE_MAX_BYTES);
    sequence_store_set_path(path);
    assert(sequence_store_save(s, s_devs, NULL, 0, NULL, err, sizeof(err)) == -2 && strstr(err, "256 KB"));
    char *after = read_text(path);
    assert(strcmp(before, after) == 0);
    free(before);
    free(after);
    assert(sequence_store_run("seq_1", err, sizeof(err)) == -1);
    cJSON_Delete(s);
}

static void test_backup_shape(void) {
    static const struct { const char *json; int ok; } cases[] = {
        { "{\"sequences\":[]}", 1 },
        { "{\"sequences\":[{\"id\":\"a\",\"name\":\"A\",\"steps\":[{\"type\":\"delay\",\"delay\":5}]}]}", 1 },
        { "{\"sequences\":[{\"name\":\"A\",\"steps\":[{\"type\":\"delay\",\"delay\":5}]}]}", 0 },
        { "{\"sequences\":[{\"id\":\"a\",\"name\":\"A\",\"steps\":[{\"type\":\"delay\",\"delay\":5}]},"
          "{\"id\":\"a\",\"name\":\"B\",\"steps\":[{\"type\":\"delay\",\"delay\":5}]}]}", 0 },
        { "{\"sequences\":[{\"id\":\"a\",\"name\":\"A\"}]}", 0 },
        { "{\"sequences\":[{\"id\":\"a\",\"name\":\"A\",\"steps\":[]}]}", 0 },
        { "{\"sequences\":[{\"id\":\"a\",\"name\":\"A\",\"steps\":[{\"type\":\"command\",\"deviceId\":\"tv\"}]}]}", 0 },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        char err[192] = {0};
        cJSON *j = cJSON_Parse(cases[i].json);
        assert(j && sequence_store_backup_shape_ok(j, err, sizeof(err)) == cases[i].ok);
        cJSON_Delete(j);
    }
}

static void test_store_crud_and_limit(const char *dir) {
    char path[256];
    snprintf(path, sizeof(path), "%s/sequences.json", dir);
    sequence_store_set_path(path);
    sequence_store_set_change_listener(on_seq_change);
    assert(sequence_store_init() == 0);

    char id[64] = {0}, err[192] = {0};
    cJSON *seq = cJSON_Parse(
        "{\"name\":\"MovieNight\",\"steps\":["
        "  {\"type\":\"command\",\"deviceId\":\"tv\",\"command\":\"Mute\"},"
        "  {\"type\":\"delay\",\"delay\":0},"
        "  {\"type\":\"command\",\"deviceId\":\"amp\",\"command\":\"VolDown\"}"
        "]}");
    assert(sequence_store_save(seq, s_devs, id, sizeof(id), NULL, err, sizeof(err)) == 0);
    assert(strcmp(id, "seq_1") == 0);
    assert(s_listener_calls == 1);
    cJSON_Delete(seq);

    /* device_users lists the sequence referencing tv and amp */
    cJSON *users = cJSON_CreateArray();
    assert(sequence_store_device_users("tv", users) == 1);
    cJSON *u0 = cJSON_GetArrayItem(users, 0);
    assert(strcmp(cJSON_GetStringValue(cJSON_GetObjectItem(u0, "type")), "sequence") == 0);
    assert(strcmp(cJSON_GetStringValue(cJSON_GetObjectItem(u0, "name")), "MovieNight") == 0);
    cJSON_Delete(users);

    /* Execute global multi-device sequence via hw_macro_start_global */
    s_ev_count = 0;
    assert(sequence_store_run("seq_1", err, sizeof(err)) == 0);
    for (int i = 0; i < 10; i++) hw_macro_tick();
    assert(s_ev_count == 2);
    assert(strcmp(s_events[0].dev, "tv") == 0 && strcmp(s_events[0].cmd, "Mute") == 0);
    assert(strcmp(s_events[1].dev, "amp") == 0 && strcmp(s_events[1].cmd, "VolDown") == 0);

    /* Fill up to 64 sequences and verify 65th is rejected with -2 */
    for (int i = 2; i <= 64; i++) {
        cJSON *s = cJSON_Parse("{\"name\":\"S\",\"steps\":[{\"type\":\"delay\",\"delay\":0}]}");
        assert(sequence_store_save(s, s_devs, id, sizeof(id), NULL, err, sizeof(err)) == 0);
        cJSON_Delete(s);
    }
    cJSON *s65 = cJSON_Parse("{\"name\":\"S65\",\"steps\":[{\"type\":\"delay\",\"delay\":0}]}");
    assert(sequence_store_save(s65, s_devs, id, sizeof(id), NULL, err, sizeof(err)) == -2);
    cJSON_Delete(s65);

    /* Clean map refs removes dangling sequenceId bindings: the button that did nothing else goes, one
     * with another binding stays, and a map without "activities" is cleaned too */
    char mpath[256];
    snprintf(mpath, sizeof(mpath), "%s/remote_slot1_map.json", dir);
    FILE *mf = fopen(mpath, "w");
    assert(mf != NULL);
    fputs("{\"activities\":{\"1\":{\"Red\":{\"action\":\"sequence\",\"type\":\"sequence\",\"sequenceId\":\"seq_1\"},\"screen_buttons\":[{\"label\":\"M\",\"action\":\"sequence\",\"sequenceId\":\"seq_1\"},"
          "{\"label\":\"N\",\"command\":\"Mute\",\"deviceId\":\"tv\",\"longPress\":{\"action\":\"sequence\",\"sequenceId\":\"seq_1\"}}],"
          "\"Green\":{\"longPress\":{\"action\":\"sequence\",\"sequenceId\":\"seq_1\"},\"longPressMs\":700}}},"
          "\"layers\":{\"night\":{\"Red\":{\"action\":\"sequence\",\"sequenceId\":\"seq_1\"}}}}", mf);
    fclose(mf);
    snprintf(mpath, sizeof(mpath), "%s/remote_slot2_map.json", dir);
    mf = fopen(mpath, "w");
    assert(mf != NULL);
    fputs("{\"1\":{\"Red\":{\"action\":\"sequence\",\"sequenceId\":\"seq_1\"},\"Blue\":{\"action\":\"sequence\",\"sequenceId\":\"seq_2\"}}}", mf);
    fclose(mf);
    assert(sequence_store_clean_map_refs("seq_1", dir) == 6);
    char *left = read_text(mpath);
    assert(!strstr(left, "seq_1") && strstr(left, "seq_2"));
    free(left);
    snprintf(mpath, sizeof(mpath), "%s/remote_slot1_map.json", dir);
    left = read_text(mpath);
    assert(!strstr(left, "seq_1") && !strstr(left, "\"M\"") && strstr(left, "\"N\"") && !strstr(left, "longPress"));
    /* a key with nothing left goes too (as {} it would hide the Off and idle bindings), its layer stays */
    assert(!strstr(left, "\"Red\"") && !strstr(left, "\"Green\"") && strstr(left, "\"night\":{}"));
    free(left);

    /* Delete seq_1 */
    int found = 0;
    assert(sequence_store_delete("seq_1", &found) == 0 && found == 1);
    assert(sequence_store_get_copy("seq_1") == NULL);
}

int main(void) {
    s_devs = cJSON_Parse(
        "{\"devices\":["
        "  {\"id\":\"tv\",\"name\":\"TV\",\"commands\":["
        "    {\"id\":\"t3\",\"name\":\"Broken\",\"raw\":\"0000 006d 0022 0002\"},"
        "    {\"id\":\"t1\",\"name\":\"Mute\",\"raw\":\"0000 006d 0022 0002\"},"
        "    {\"id\":\"t2\",\"name\":\"MyMacro\",\"transport\":\"macro\",\"macroSteps\":[{\"type\":\"command\",\"command\":\"Mute\"}]}"
        "  ]},"
        "  {\"id\":\"amp\",\"name\":\"Amp\",\"commands\":["
        "    {\"id\":\"a1\",\"name\":\"VolDown\",\"raw\":\"0000 006d 0022 0003\"}"
        "  ]}"
        "]}");
    assert(s_devs != NULL);

    char tmpl[] = "/tmp/hng_seq_test.XXXXXX";
    char *dir = mkdtemp(tmpl);
    assert(dir != NULL);

    test_validation();
    test_store_crud_and_limit(dir);
    test_run_hold_and_stop(dir);
    test_unreadable_file(dir);
    test_backup_shape();

    /* Clean up temp dir */
    char cmd[300];
    snprintf(cmd, sizeof(cmd), "rm -rf %s", dir);
    int rm_rc = system(cmd);
    (void)rm_rc;
    cJSON_Delete(s_devs);
    printf("[+] test_global_sequences passed\n");
    return 0;
}
