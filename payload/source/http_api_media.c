#define _GNU_SOURCE
#include "http_api_media.h"

#if HARMONY_NOW_PLAYING_V2

#include "config_sanitize.h"
#include "config_store.h"
#include "device_state.h"
#include "ha_catalog.h"
#include "ha_command.h"
#include "http_util.h"
#include "hub_cmd.h"
#include "hw_action.h"
#include "media_cover.h"
#include "media_now_playing.h"
#include "orchestrator.h"
#include "plugin_mgr.h"
#include "rf_state.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

static pthread_mutex_t g_media_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_wait_cond = PTHREAD_COND_INITIALIZER;
static int g_media_inited;
static np_watch_t g_watch;
static np_hold_t g_hold;
static np_wait_key_t g_wait_key;
static char g_wait_button[64];
static int g_wait_is_blocking;
static media_wait_done_fn g_wait_done;
static void *g_wait_done_arg;
static int g_wait_origin;
static int g_wait_mqtt_login;
static int g_wait_slot;
static unsigned g_wait_resolved_seq;
static np_key_status_t g_wait_resolved_status;
static char g_wait_resolved_dev[64];
static int g_wait_resolved_ctl = -1;
static int g_wait_resolved_has_val;
static int g_wait_resolved_val;
static char g_last_activity[64];
static char g_last_media_dev[64];
static char g_last_watch_devs[512];
static char g_last_seek_dev[64];
static long long g_last_seek_ms;
static int g_last_seek_pos;

/* hub_rf sync (docs/NOW_PLAYING_DESIGN.md sections 5 & 7):
 * - pulls GET /api/rf/media-watch once at start (and clears slots when hub_rf is down)
 * - pushes POST /api/rf/now-playing on change (at most once/sec) and once at start */
static int g_rf_np_inflight;
static int g_rf_np_need_watch = 1;
static int g_rf_np_need_push = 1;
static int g_rf_np_last_playing;
static int g_rf_np_last_has_pos;
static int g_rf_np_last_pos;
static long long g_rf_np_last_pos_ms;
static long long g_rf_np_last_push_ms;
static long long g_rf_np_last_check_ms;
static long long g_rf_np_next_retry_ms;
static char *g_rf_np_last_sig;

static int rf_np_port(void) {
#ifdef TEST_HARNESS
    const char *p = getenv("HARMONY_TEST_RF_PORT");
    if (p && atoi(p) > 0) return atoi(p);
#endif
    return RF_API_PORT;
}

typedef struct {
    int do_watch;
    char *push_body;
    char *push_sig;
    int push_playing;
    int push_has_pos;
    int push_pos;
    long long push_ms;
} rf_np_job_t;

static int rf_local_get_json(const char *path, cJSON **out) {
    if (out) *out = NULL;
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return -1;
    struct timeval tv = { .tv_sec = 0, .tv_usec = 300000 };
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    struct sockaddr_in sin;
    memset(&sin, 0, sizeof(sin));
    sin.sin_family = AF_INET;
    sin.sin_port = htons((uint16_t)rf_np_port());
    sin.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(s, (struct sockaddr *)&sin, sizeof(sin)) != 0) {
        close(s);
        return -1;
    }
    char req[256];
    int rl = snprintf(req, sizeof(req),
                      "GET %s HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nConnection: close\r\n\r\n",
                      path, rf_np_port());
    if (rl <= 0 || send(s, req, (size_t)rl, MSG_NOSIGNAL) <= 0) {
        close(s);
        return -1;
    }
    char buf[2048];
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

static long long media_mono_ms(void);
static void media_ensure_init_locked(void);
static void overlay_hold_on_state(cJSON *state, const np_hold_t *h);
static int calc_position(int playing, int has_elapsed, int elapsed, long long elapsed_mono_ms,
                         int has_duration, int duration, long long now_ms);
static int read_active_activity(char *act_id, size_t act_sz,
                                char *media_dev, size_t md_sz,
                                char dev_ids[][64], const char *dev_ptrs[], int max_ids, int *n_devs);
static void build_hold_overlay_locked(ds_np_hold_t *out);

static void *rf_np_worker(void *arg) {
    rf_np_job_t *job = (rf_np_job_t *)arg;
    int watch_ok = 1;
    int push_ok = 1;

    if (job->do_watch) {
        cJSON *w = NULL;
        int st = rf_local_get_json("/api/rf/media-watch", &w);
        if (st == 200 && cJSON_IsObject(w)) {
            int slots[NP_MAX_SLOTS];
            int ns = 0;
            const cJSON *arr = cJSON_GetObjectItemCaseSensitive(w, "slots");
            const cJSON *it = NULL;
            cJSON_ArrayForEach(it, arr) {
                if (cJSON_IsNumber(it) && it->valueint >= 1 && it->valueint <= NP_MAX_SLOTS && ns < NP_MAX_SLOTS) {
                    slots[ns++] = it->valueint;
                }
            }
            pthread_mutex_lock(&g_media_lock);
            media_ensure_init_locked();
            np_watch_set_slots(&g_watch, slots, ns);
            pthread_mutex_unlock(&g_media_lock);
            watch_ok = 1;
        } else {
            pthread_mutex_lock(&g_media_lock);
            media_ensure_init_locked();
            np_watch_set_slots(&g_watch, NULL, 0);
            pthread_mutex_unlock(&g_media_lock);
            watch_ok = 0;
        }
        cJSON_Delete(w);
    }

    if (job->push_body) {
        int st = hub_rf_request("POST", "/api/rf/now-playing", job->push_body);
        push_ok = (st == 200);
        if (!push_ok) {
            pthread_mutex_lock(&g_media_lock);
            media_ensure_init_locked();
            np_watch_set_slots(&g_watch, NULL, 0);
            pthread_mutex_unlock(&g_media_lock);
        }
    }

    long long done_ms = media_mono_ms();
    pthread_mutex_lock(&g_media_lock);
    if (job->do_watch) {
        g_rf_np_need_watch = !watch_ok;
        if (!watch_ok) g_rf_np_next_retry_ms = done_ms + 5000LL;
    }
    if (job->push_body) {
        if (push_ok) {
            g_rf_np_need_push = 0;
            g_rf_np_last_push_ms = job->push_ms;
            g_rf_np_last_playing = job->push_playing;
            g_rf_np_last_has_pos = job->push_has_pos;
            g_rf_np_last_pos = job->push_pos;
            g_rf_np_last_pos_ms = job->push_ms;
            free(g_rf_np_last_sig);
            g_rf_np_last_sig = job->push_sig;
            job->push_sig = NULL;
        } else {
            g_rf_np_need_push = 1;
            g_rf_np_next_retry_ms = done_ms + 5000LL;
        }
    }
    g_rf_np_inflight = 0;
    pthread_mutex_unlock(&g_media_lock);

    free(job->push_body);
    free(job->push_sig);
    free(job);
    return NULL;
}

static cJSON *build_now_playing_json(long long now, int *out_playing,
                                     int *out_has_pos, int *out_pos,
                                     char **out_sig) {
    char aid[64], mdev[64], dids[32][64];
    const char *dptrs[32];
    int nd = 0;
    int running = read_active_activity(aid, sizeof(aid), mdev, sizeof(mdev), dids, dptrs, 32, &nd);

    if (out_playing) *out_playing = 0;
    if (out_has_pos) *out_has_pos = 0;
    if (out_pos) *out_pos = 0;
    if (out_sig) *out_sig = NULL;

    cJSON *resp = cJSON_CreateObject();
    if (!resp) return NULL;
    cJSON_AddBoolToObject(resp, "ok", 1);
    if (running && aid[0]) cJSON_AddStringToObject(resp, "activity", aid);
    else cJSON_AddNullToObject(resp, "activity");

    int selected = 0;
    if (running && strcmp(mdev, "none") != 0) {
        ds_np_hold_t ov;
        np_hold_t hold_copy;
        pthread_mutex_lock(&g_media_lock);
        media_ensure_init_locked();
        build_hold_overlay_locked(&ov);
        hold_copy = g_hold;
        pthread_mutex_unlock(&g_media_lock);

        ds_np_sel_t sel;
        if (device_state_select_now_playing(mdev, dptrs, nd, &ov, &sel)) {
            cJSON *arr = device_state_entries(sel.device);
            cJSON *entry = (arr && cJSON_GetArraySize(arr) > 0) ? cJSON_DetachItemFromArray(arr, 0) : NULL;
            cJSON_Delete(arr);
            if (entry) {
                selected = 1;
                cJSON_AddStringToObject(resp, "device", sel.device);
                int is_held = sel.from_hold && hold_copy.active && strcmp(hold_copy.device, sel.device) == 0;
                if (is_held) {
                    overlay_hold_on_state(entry, &hold_copy);
                    cJSON_AddBoolToObject(resp, "held", 1);
                    if (out_playing) *out_playing = hold_copy.playing;
                    if (hold_copy.has_elapsed) {
                        int pos = calc_position(hold_copy.playing, 1, hold_copy.elapsed,
                                                hold_copy.elapsed_ms, hold_copy.has_duration,
                                                hold_copy.duration, now);
                        cJSON_AddNumberToObject(resp, "position", (double)pos);
                        if (out_has_pos) *out_has_pos = 1;
                        if (out_pos) *out_pos = pos;
                    } else {
                        cJSON_AddNullToObject(resp, "position");
                    }
                } else {
                    ds_media_view_t mv;
                    if (device_state_get_media_view(sel.device, &mv)) {
                        if (out_playing) *out_playing = mv.playing;
                        if (mv.has_elapsed) {
                            int pos = calc_position(mv.playing, 1, mv.elapsed, mv.elapsed_mono_ms,
                                                    mv.has_duration, mv.duration, now);
                            cJSON_AddNumberToObject(resp, "position", (double)pos);
                            if (out_has_pos) *out_has_pos = 1;
                            if (out_pos) *out_pos = pos;
                        } else {
                            cJSON_AddNullToObject(resp, "position");
                        }
                    } else {
                        cJSON_AddNullToObject(resp, "position");
                    }
                }
                cJSON_AddItemToObject(resp, "state", entry);
            }
        }
    }
    if (!selected) {
        cJSON_AddNullToObject(resp, "device");
        cJSON_AddNullToObject(resp, "position");
        cJSON_AddNullToObject(resp, "state");
    }
    if (out_sig) {
        cJSON *sig_obj = cJSON_Duplicate(resp, 1);
        if (sig_obj) {
            cJSON_DeleteItemFromObjectCaseSensitive(sig_obj, "position");
            cJSON *st = cJSON_GetObjectItemCaseSensitive(sig_obj, "state");
            if (cJSON_IsObject(st)) {
                cJSON_DeleteItemFromObjectCaseSensitive(st, "elapsed");
                cJSON_DeleteItemFromObjectCaseSensitive(st, "elapsedAt");
            }
            *out_sig = cJSON_PrintUnformatted(sig_obj);
            cJSON_Delete(sig_obj);
        }
    }
    return resp;
}

static void maybe_sync_hub_rf(long long now) {
    int need_watch = 0, need_push = 0, inflight = 0;
    long long last_check = 0, next_retry = 0;
    pthread_mutex_lock(&g_media_lock);
    inflight = g_rf_np_inflight;
    need_watch = g_rf_np_need_watch;
    need_push = g_rf_np_need_push;
    last_check = g_rf_np_last_check_ms;
    next_retry = g_rf_np_next_retry_ms;
    int due_check = (need_push || last_check == 0 || now - last_check >= 1000LL);
    if (due_check && !inflight && !(next_retry > 0 && now < next_retry)) {
        g_rf_np_last_check_ms = now;
    }
    pthread_mutex_unlock(&g_media_lock);
    if (inflight) return;
    if (next_retry > 0 && now < next_retry) return;

    int do_push = 0;
    char *push_body = NULL;
    char *push_sig = NULL;
    int playing = 0, has_pos = 0, pos = 0;

    if (due_check) {
        cJSON *snap = build_now_playing_json(now, &playing, &has_pos, &pos, &push_sig);
        if (snap) {
            int changed = need_push;
            pthread_mutex_lock(&g_media_lock);
            if (!g_rf_np_last_sig || !push_sig || strcmp(g_rf_np_last_sig, push_sig) != 0) {
                changed = 1;
            } else if (playing != g_rf_np_last_playing || has_pos != g_rf_np_last_has_pos) {
                changed = 1;
            } else if (has_pos) {
                int exp_pos = g_rf_np_last_pos;
                if (g_rf_np_last_playing == 1 && now > g_rf_np_last_pos_ms) {
                    exp_pos += (int)((now - g_rf_np_last_pos_ms) / 1000LL);
                }
                int diff = pos - exp_pos;
                if (diff < 0) diff = -diff;
                if (diff > 2) changed = 1;
            }
            pthread_mutex_unlock(&g_media_lock);
            if (changed) {
                push_body = cJSON_PrintUnformatted(snap);
                if (push_body) do_push = 1;
            }
            cJSON_Delete(snap);
        }
    }

    if (!need_watch && !do_push) {
        free(push_sig);
        return;
    }

    rf_np_job_t *job = (rf_np_job_t *)calloc(1, sizeof(*job));
    if (!job) {
        free(push_body);
        free(push_sig);
        return;
    }
    job->do_watch = need_watch;
    job->push_body = do_push ? push_body : NULL;
    job->push_sig = do_push ? push_sig : NULL;
    job->push_playing = playing;
    job->push_has_pos = has_pos;
    job->push_pos = pos;
    job->push_ms = now;
    if (!do_push) {
        free(push_body);
        free(push_sig);
    }

    pthread_mutex_lock(&g_media_lock);
    g_rf_np_inflight = 1;
    pthread_mutex_unlock(&g_media_lock);

    pthread_t th;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 128 * 1024);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&th, &attr, rf_np_worker, job) != 0) {
        pthread_mutex_lock(&g_media_lock);
        g_rf_np_inflight = 0;
        g_rf_np_next_retry_ms = now + 5000LL;
        pthread_mutex_unlock(&g_media_lock);
        free(job->push_body);
        free(job->push_sig);
        free(job);
    }
    pthread_attr_destroy(&attr);
}

#define NP_MAX_HELD_KEYS 16
#define NP_HELD_KEY_TTL_MS 60000LL

typedef struct {
    int active;
    unsigned seq;
    int slot;
    char button[64];
    char device[64];
    int ctl;
    long long last_ms;
} np_held_key_t;

static np_held_key_t g_held_keys[NP_MAX_HELD_KEYS];
static unsigned g_held_key_seq;

static unsigned held_key_record(int slot, const char *button, const char *device, int ctl, long long now_ms) {
    if (!button || !button[0] || !device || !device[0] || ctl < 0) return 0;
    pthread_mutex_lock(&g_media_lock);
    int idx = -1;
    int oldest = 0;
    for (int i = 0; i < NP_MAX_HELD_KEYS; i++) {
        if (g_held_keys[i].active && g_held_keys[i].slot == slot &&
            strcmp(g_held_keys[i].button, button) == 0) {
            idx = i;
            break;
        }
        if (!g_held_keys[i].active && idx < 0) idx = i;
        if (g_held_keys[i].last_ms < g_held_keys[oldest].last_ms) oldest = i;
    }
    if (idx < 0) idx = oldest;
    unsigned seq = ++g_held_key_seq;
    if (seq == 0) seq = ++g_held_key_seq;
    g_held_keys[idx].active = 1;
    g_held_keys[idx].seq = seq;
    g_held_keys[idx].slot = slot;
    snprintf(g_held_keys[idx].button, sizeof(g_held_keys[idx].button), "%s", button);
    snprintf(g_held_keys[idx].device, sizeof(g_held_keys[idx].device), "%s", device);
    g_held_keys[idx].ctl = ctl;
    g_held_keys[idx].last_ms = now_ms;
    pthread_mutex_unlock(&g_media_lock);
    return seq;
}

static void held_key_clear(int slot, const char *button) {
    if (!button || !button[0]) return;
    pthread_mutex_lock(&g_media_lock);
    for (int i = 0; i < NP_MAX_HELD_KEYS; i++) {
        if (g_held_keys[i].active && g_held_keys[i].slot == slot &&
            strcmp(g_held_keys[i].button, button) == 0) {
            g_held_keys[i].active = 0;
        }
    }
    pthread_mutex_unlock(&g_media_lock);
}

static void held_key_clear_if_seq(int slot, const char *button, unsigned seq) {
    if (!button || !button[0] || seq == 0) return;
    pthread_mutex_lock(&g_media_lock);
    for (int i = 0; i < NP_MAX_HELD_KEYS; i++) {
        if (g_held_keys[i].active && g_held_keys[i].seq == seq &&
            g_held_keys[i].slot == slot &&
            strcmp(g_held_keys[i].button, button) == 0) {
            g_held_keys[i].active = 0;
        }
    }
    pthread_mutex_unlock(&g_media_lock);
}

static int held_key_lookup(int slot, const char *button, const char *action_str, long long now_ms,
                           char *out_dev, size_t dev_sz, int *out_ctl) {
    if (!button || !button[0] || !action_str) return 0;
    int is_release = (strcmp(action_str, "release") == 0);
    if (!is_release && strcmp(action_str, "hold") != 0) return 0;
    int found = 0;
    pthread_mutex_lock(&g_media_lock);
    for (int i = 0; i < NP_MAX_HELD_KEYS; i++) {
        if (!g_held_keys[i].active) continue;
        if (now_ms - g_held_keys[i].last_ms > NP_HELD_KEY_TTL_MS) {
            g_held_keys[i].active = 0;
            continue;
        }
        if (g_held_keys[i].slot == slot && strcmp(g_held_keys[i].button, button) == 0) {
            snprintf(out_dev, dev_sz, "%s", g_held_keys[i].device);
            *out_ctl = g_held_keys[i].ctl;
            if (is_release) g_held_keys[i].active = 0;
            else g_held_keys[i].last_ms = now_ms;
            found = 1;
            break;
        }
    }
    pthread_mutex_unlock(&g_media_lock);
    return found;
}

static long long media_mono_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000LL + (long long)(ts.tv_nsec / 1000000L);
}

static void media_ensure_init_locked(void) {
    if (!g_media_inited) {
        np_watch_init(&g_watch);
        np_hold_clear(&g_hold);
        np_wait_key_cancel(&g_wait_key);
        g_wait_button[0] = '\0';
        g_wait_is_blocking = 0;
        g_wait_done = NULL;
        g_wait_done_arg = NULL;
        g_wait_origin = HA_ORIGIN_API;
        g_wait_mqtt_login = 0;
        g_wait_slot = 0;
        g_wait_resolved_seq = 0;
        g_wait_resolved_status = NP_KEY_IDLE;
        g_wait_resolved_dev[0] = '\0';
        g_wait_resolved_ctl = -1;
        g_wait_resolved_has_val = 0;
        g_wait_resolved_val = 0;
        g_last_activity[0] = '\0';
        g_last_media_dev[0] = '\0';
        g_last_watch_devs[0] = '\0';
        g_last_seek_dev[0] = '\0';
        g_last_seek_ms = 0;
        g_last_seek_pos = 0;
        g_media_inited = 1;
    }
}

static void id_to_buf(const cJSON *jid, char *out, size_t sz) {
    out[0] = '\0';
    if (!jid || sz == 0) return;
    if (cJSON_IsString(jid) && jid->valuestring) snprintf(out, sz, "%s", jid->valuestring);
    else if (cJSON_IsNumber(jid)) snprintf(out, sz, "%lld", (long long)jid->valuedouble);
}

static const char *playing_name(int p) {
    if (p == 1) return "playing";
    if (p == 2) return "paused";
    if (p == 3) return "idle";
    return NULL;
}

static const char *repeat_name(int r) {
    if (r == 1) return "off";
    if (r == 2) return "one";
    if (r == 3) return "all";
    return NULL;
}

static int action_code(const char *a) {
    if (!a || strcmp(a, "tap") == 0) return HW_BTN_ACTION_TAP;
    if (strcmp(a, "press") == 0) return HW_BTN_ACTION_PRESS;
    if (strcmp(a, "hold") == 0) return HW_BTN_ACTION_REPEAT;
    if (strcmp(a, "release") == 0) return HW_BTN_ACTION_RELEASE;
    return HW_BTN_ACTION_TAP;
}

static void json_set_if_null(cJSON *obj, const char *key, cJSON *val) {
    if (!obj || !val) {
        cJSON_Delete(val);
        return;
    }
    const cJSON *cur = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!cur || cJSON_IsNull(cur)) {
        if (cur) cJSON_ReplaceItemInObjectCaseSensitive(obj, key, val);
        else cJSON_AddItemToObject(obj, key, val);
    } else {
        cJSON_Delete(val);
    }
}

static void overlay_hold_on_state(cJSON *state, const np_hold_t *h) {
    if (!state || !h || !h->active) return;
    const char *pn = playing_name(h->playing);
    if (pn) json_set_if_null(state, "playing", cJSON_CreateString(pn));
    if (h->title[0]) json_set_if_null(state, "title", cJSON_CreateString(h->title));
    if (h->artist[0]) json_set_if_null(state, "artist", cJSON_CreateString(h->artist));
    if (h->album[0]) json_set_if_null(state, "album", cJSON_CreateString(h->album));
    if (h->app[0]) json_set_if_null(state, "app", cJSON_CreateString(h->app));
    if (h->has_elapsed) json_set_if_null(state, "elapsed", cJSON_CreateNumber((double)h->elapsed));
    if (h->has_elapsed && h->elapsed_wall_ms > 0) {
        json_set_if_null(state, "elapsedAt", cJSON_CreateNumber((double)h->elapsed_wall_ms));
    }
    if (h->has_duration) json_set_if_null(state, "duration", cJSON_CreateNumber((double)h->duration));
    if (h->has_shuffle) json_set_if_null(state, "shuffle", cJSON_CreateBool(h->shuffle));
    const char *rn = h->has_repeat ? repeat_name(h->repeat) : NULL;
    if (rn) json_set_if_null(state, "repeat", cJSON_CreateString(rn));
    if (h->cover_hash[0]) json_set_if_null(state, "coverHash", cJSON_CreateString(h->cover_hash));
    if (h->has_controls) {
        const cJSON *cur = cJSON_GetObjectItemCaseSensitive(state, "controls");
        if (!cur || cJSON_IsNull(cur)) {
            cJSON *ca = cJSON_CreateArray();
            for (int c = 0; ca && c < MC_COUNT; c++) {
                if (h->controls & MC_BIT(c)) cJSON_AddItemToArray(ca, cJSON_CreateString(media_control_name(c)));
            }
            json_set_if_null(state, "controls", ca);
        }
    }
}

static int calc_position(int playing, int has_elapsed, int elapsed, long long elapsed_mono_ms,
                         int has_duration, int duration, long long now_ms) {
    int pos = elapsed;
    if (!has_elapsed) return 0;
    if (playing == 1 && elapsed_mono_ms > 0 && now_ms > elapsed_mono_ms) {
        long long delta = (now_ms - elapsed_mono_ms) / 1000LL;
        if (delta > 0) pos += (int)delta;
    }
    if (pos < 0) pos = 0;
    if (has_duration && duration >= 0 && pos > duration) pos = duration;
    return pos;
}

/* Read the active activity's mediaDevice and deviceIds (up to max_ids).
 * Returns 1 if an activity is running (not "-1" / ""), else 0. */
static int read_active_activity(char *act_id, size_t act_sz,
                                char *media_dev, size_t md_sz,
                                char dev_ids[][64], const char *dev_ptrs[], int max_ids, int *n_devs) {
    act_id[0] = '\0';
    media_dev[0] = '\0';
    *n_devs = 0;
    const char *cur = orch_get_current_activity();
    if (!cur || !cur[0] || strcmp(cur, "-1") == 0) return 0;
    snprintf(act_id, act_sz, "%s", cur);

    cfg_snap_t *snap = NULL;
    const cJSON *root = config_store_activities_acquire(&snap);
    const cJSON *acts = root ? (cJSON_IsArray(root) ? root : cJSON_GetObjectItemCaseSensitive(root, "activities")) : NULL;
    const cJSON *a = NULL;
    int found = 0;
    cJSON_ArrayForEach(a, acts) {
        char id[64];
        id_to_buf(cJSON_GetObjectItemCaseSensitive(a, "id"), id, sizeof(id));
        if (strcmp(id, cur) != 0) continue;
        found = 1;
        const char *md = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(a, "mediaDevice"));
        if (md && md[0]) snprintf(media_dev, md_sz, "%s", md);
        const cJSON *darr = cJSON_GetObjectItemCaseSensitive(a, "deviceIds");
        const cJSON *di = NULL;
        cJSON_ArrayForEach(di, darr) {
            if (*n_devs >= max_ids) break;
            id_to_buf(di, dev_ids[*n_devs], 64);
            if (dev_ids[*n_devs][0]) {
                dev_ptrs[*n_devs] = dev_ids[*n_devs];
                (*n_devs)++;
            }
        }
        break;
    }
    config_store_release(&snap);
    return found;
}

static void build_hold_overlay_locked(ds_np_hold_t *out) {
    memset(out, 0, sizeof(*out));
    if (!g_hold.active) return;
    snprintf(out->device, sizeof(out->device), "%s", g_hold.device);
    out->playing = g_hold.playing;
    out->has_title = g_hold.title[0] ? 1 : 0;
}

static cJSON *json_err_obj(const char *msg) {
    cJSON *o = cJSON_CreateObject();
    if (!o) return NULL;
    cJSON_AddBoolToObject(o, "ok", 0);
    cJSON_AddStringToObject(o, "error", msg);
    return o;
}

static int find_plain_cmd(const cJSON *dev, const char *ctl_name, char *out_name, size_t out_sz) {
    const cJSON *cmds = cJSON_GetObjectItemCaseSensitive(dev, "commands");
    const cJSON *c = NULL;
    cJSON_ArrayForEach(c, cmds) {
        const char *n = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(c, "name"));
        if (!n || !n[0]) continue;
        if (strcasecmp(n, ctl_name) == 0 ||
            (strcmp(ctl_name, "Mute") == 0 && strcasecmp(n, "VolumeMute") == 0)) {
            snprintf(out_name, out_sz, "%s", n);
            return 1;
        }
    }
    return 0;
}

static int device_belongs_to_plugin(const cJSON *dlist, const char *dev_id, const char *plugin_id) {
    const cJSON *di = NULL;
    cJSON_ArrayForEach(di, dlist) {
        char did[64];
        id_to_buf(cJSON_GetObjectItemCaseSensitive(di, "id"), did, sizeof(did));
        if (strcmp(did, dev_id) != 0) continue;
        char pid[64] = {0};
        if (plugin_mgr_device_plugin_id(di, pid, sizeof(pid)) && strcmp(pid, plugin_id) == 0) return 1;
        return 0;
    }
    return 0;
}

static void send_watch_datagrams(int active, const char *const *devs, int n_devs) {
    char plugins[16][64];
    int np = plugin_mgr_get_media_sources(plugins, 16);
    if (np <= 0) return;

    cfg_snap_t *dsnap = NULL;
    const cJSON *droot = config_store_devices_acquire(&dsnap);
    const cJSON *dlist = droot ? cJSON_GetObjectItemCaseSensitive(droot, "devices") : NULL;
    long ts = (long)time(NULL);

    for (int i = 0; i < np; i++) {
        if (!plugin_mgr_is_safe_id(plugins[i])) continue;
        cJSON *msg = cJSON_CreateObject();
        if (!msg) continue;
        cJSON_AddStringToObject(msg, "type", "media_watch");
        cJSON_AddStringToObject(msg, "plugin_id", plugins[i]);
        cJSON *arr = cJSON_CreateArray();
        int mine = 0;
        if (active && arr && dlist) {
            for (int j = 0; j < n_devs; j++) {
                if (device_belongs_to_plugin(dlist, devs[j], plugins[i])) {
                    cJSON_AddItemToArray(arr, cJSON_CreateString(devs[j]));
                    mine++;
                }
            }
        }
        cJSON_AddBoolToObject(msg, "active", (active && mine > 0) ? 1 : 0);
        cJSON_AddItemToObject(msg, "devices", arr);
        cJSON_AddNumberToObject(msg, "ts", (double)ts);
        char *json = cJSON_PrintUnformatted(msg);
        cJSON_Delete(msg);
        if (!json) continue;
        int s = socket(AF_UNIX, SOCK_DGRAM, 0);
        if (s >= 0) {
            struct sockaddr_un sun;
            memset(&sun, 0, sizeof(sun));
            sun.sun_family = AF_UNIX;
            snprintf(sun.sun_path, sizeof(sun.sun_path), HARMONY_PLUGINS_RUN_DIR "/%s.sock", plugins[i]);
            (void)sendto(s, json, strlen(json), MSG_DONTWAIT | MSG_NOSIGNAL,
                         (struct sockaddr *)&sun, sizeof(sun));
            close(s);
        }
        free(json);
    }
    config_store_release(&dsnap);
}

static void init_default_mctx(media_control_ctx_t *mctx) {
    memset(mctx, 0, sizeof(*mctx));
    mctx->origin = HA_ORIGIN_API;
    mctx->route = HA_ORIGIN_API;
    mctx->wait = HA_WAIT_NONE;
}

int http_api_media_control_exec_ctx(const cJSON *params, media_control_ctx_t *mctx, cJSON **out_resp) {
    media_control_ctx_t def;
    if (!mctx) {
        init_default_mctx(&def);
        mctx = &def;
    }
    mctx->waiting = 0;
    mctx->resolved_device[0] = '\0';
    mctx->resolved_control[0] = '\0';
    *out_resp = NULL;

    if (!cJSON_IsObject(params)) {
        *out_resp = json_err_obj("JSON object required");
        return 400;
    }
    const char *ctl_name = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(params, "control"));
    int ctl = media_control_from_name(ctl_name);
    if (ctl < 0) {
        *out_resp = json_err_obj("unknown control");
        return 400;
    }
    const cJSON *jv = cJSON_GetObjectItemCaseSensitive(params, "value");
    int has_value = 0, value = -1;
    if (jv && !cJSON_IsNull(jv)) {
        if (!cJSON_IsNumber(jv) || jv->valuedouble != (double)jv->valueint) {
            *out_resp = json_err_obj("value must be an integer");
            return 400;
        }
        has_value = 1;
        value = jv->valueint;
    }
    /* Fix 2: WS/MQTT put the action name ("media_control") in "action" and the press action in "cmdAction". */
    const char *act_key = mctx->action_from_cmd_action ? "cmdAction" : "action";
    const cJSON *jact = cJSON_GetObjectItemCaseSensitive(params, act_key);
    const char *act_str = NULL;
    if (jact && !cJSON_IsNull(jact)) {
        if (!cJSON_IsString(jact)) {
            *out_resp = json_err_obj("invalid action");
            return 400;
        }
        act_str = jact->valuestring;
    }

    /* Fix 11: accept string or integer device id; reject bool/float/object/array with 400. */
    char target[64] = {0};
    const cJSON *jdev = cJSON_GetObjectItemCaseSensitive(params, "device");
    if (jdev && !cJSON_IsNull(jdev)) {
        if (cJSON_IsString(jdev)) {
            if (jdev->valuestring && jdev->valuestring[0]) {
                snprintf(target, sizeof(target), "%s", jdev->valuestring);
            }
        } else if (cJSON_IsNumber(jdev) && jdev->valuedouble == (double)(long long)jdev->valuedouble) {
            snprintf(target, sizeof(target), "%lld", (long long)jdev->valuedouble);
        } else {
            *out_resp = json_err_obj("device must be a string or integer id");
            return 400;
        }
    }

    if (!target[0]) {
        char aid[64], mdev[64], dids[32][64];
        const char *dptrs[32];
        int nd = 0;
        if (!read_active_activity(aid, sizeof(aid), mdev, sizeof(mdev), dids, dptrs, 32, &nd) ||
            strcmp(mdev, "none") == 0) {
            *out_resp = json_err_obj("no active media device");
            return 404;
        }
        ds_np_hold_t ov;
        pthread_mutex_lock(&g_media_lock);
        media_ensure_init_locked();
        build_hold_overlay_locked(&ov);
        pthread_mutex_unlock(&g_media_lock);
        ds_np_sel_t sel;
        if (device_state_select_now_playing(mdev, dptrs, nd, &ov, &sel)) {
            snprintf(target, sizeof(target), "%s", sel.device);
        } else if (mdev[0]) {
            snprintf(target, sizeof(target), "%s", mdev);
        } else {
            *out_resp = json_err_obj("no active media device");
            return 404;
        }
    }

    ds_media_view_t mv;
    (void)device_state_get_media_view(target, &mv);

    cfg_snap_t *dsnap = NULL;
    const cJSON *droot = config_store_devices_acquire(&dsnap);
    const cJSON *dlist = droot ? cJSON_GetObjectItemCaseSensitive(droot, "devices") : NULL;
    const cJSON *dev_obj = NULL;
    const cJSON *di = NULL;
    cJSON_ArrayForEach(di, dlist) {
        char did[64];
        id_to_buf(cJSON_GetObjectItemCaseSensitive(di, "id"), did, sizeof(did));
        if (strcmp(did, target) == 0) { dev_obj = di; break; }
    }
    if (!dev_obj) {
        config_store_release(&dsnap);
        *out_resp = json_err_obj("device not found");
        return 404;
    }

    char dev_name[64] = {0};
    const char *dn = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(dev_obj, "name"));
    if (dn) snprintf(dev_name, sizeof(dev_name), "%s", dn);

    char plugin_id[64] = {0};
    int is_plugin_src = (mv.found && mv.source == STATE_SRC_PLUGIN && mv.plugin[0]);
    if (is_plugin_src) {
        snprintf(plugin_id, sizeof(plugin_id), "%s", mv.plugin);
    } else if (mctx->ignore_controls) {
        const char *ss = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(dev_obj, "stateSource"));
        if (ss && strcmp(ss, "plugin") == 0 &&
            plugin_mgr_device_plugin_id(dev_obj, plugin_id, sizeof(plugin_id))) {
            is_plugin_src = 1;
        }
    }
    int is_media_src = is_plugin_src && plugin_mgr_is_media_source(plugin_id);
    int is_ha = ha_is_device(dev_obj);
    const cJSON *ha_cmd_obj = is_ha ? ha_find_command_by_control(dev_obj, ctl_name) : NULL;
    char plain_cmd[64] = {0};
    int has_plain = find_plain_cmd(dev_obj, ctl_name, plain_cmd, sizeof(plain_cmd));

    np_route_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.state_source_plugin = is_plugin_src;
    ctx.plugin_is_media_source = is_media_src;
    ctx.is_ha_device = is_ha;
    ctx.controls_known = mctx->ignore_controls ? 0 : mv.controls_known;
    ctx.controls_mask = mctx->ignore_controls ? 0 : mv.controls_mask;
    ctx.ha_has_control = ha_cmd_obj != NULL;
    ctx.plain_has_cmd = has_plain;
    ctx.has_duration = mv.has_duration;
    ctx.duration = mv.duration;

    np_route_result_t rr;
    np_route_control(&ctx, ctl, has_value, value, act_str, &rr);
    if (rr.http_status != 200) {
        config_store_release(&dsnap);
        *out_resp = json_err_obj(rr.error ? rr.error : "refused");
        return rr.http_status;
    }

    snprintf(mctx->resolved_device, sizeof(mctx->resolved_device), "%s", target);
    snprintf(mctx->resolved_control, sizeof(mctx->resolved_control), "%s", ctl_name);
    if (mctx->done_device && mctx->done_device_sz) {
        snprintf(mctx->done_device, mctx->done_device_sz, "%s", target);
    }
    if (mctx->done_control && mctx->done_control_sz) {
        snprintf(mctx->done_control, mctx->done_control_sz, "%s", ctl_name);
    }

    int is_live = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(params, "live"));
    int btn_act = action_code(rr.action);

    if (rr.kind == NP_ROUTE_NONE) {
        /* Fix 9: hold/release on non-holdable control sends nothing (no double fire). */
        config_store_release(&dsnap);
        cJSON *ok = cJSON_CreateObject();
        if (ok) {
            cJSON_AddBoolToObject(ok, "ok", 1);
            cJSON_AddStringToObject(ok, "device", target);
            cJSON_AddStringToObject(ok, "control", ctl_name);
        }
        *out_resp = ok;
        return 200;
    }

    if (rr.kind == NP_ROUTE_PLUGIN_CONTROL) {
        int rc = hw_plugin_media_control_send(plugin_id, target, dev_name, ctl_name,
                                              btn_act, rr.value, dev_obj);
        config_store_release(&dsnap);
        if (rc != 0) {
            *out_resp = json_err_obj("failed to send media control");
            return 503;
        }
    } else if (rr.kind == NP_ROUTE_HA_CONTROL && ha_cmd_obj) {
        /* Fix 6 & 7: copy identifiers, release snapshot, then send through hw_action.c so all
         * 12.1 gates (auth on, MQTT broker login, port 8088) and 12.4 result waiting apply. */
        char ha_cmd_id[64] = {0};
        char ha_cmd_name[64] = {0};
        const char *cid = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(ha_cmd_obj, "id"));
        const char *cn = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(ha_cmd_obj, "name"));
        if (cid) snprintf(ha_cmd_id, sizeof(ha_cmd_id), "%s", cid);
        if (cn) snprintf(ha_cmd_name, sizeof(ha_cmd_name), "%s", cn);

        cJSON *ha_val = NULL;
        if (ctl == MC_SET_VOLUME) {
            ha_val = cJSON_CreateNumber((double)rr.value / 100.0);
        } else if (ctl == MC_SEEK_TO && mv.has_duration && mv.duration > 0) {
            ha_val = cJSON_CreateNumber((double)rr.value / (double)mv.duration);
        } else if (ctl == MC_SHUFFLE) {
            int on = (rr.value == 1) ? 1 : (rr.value == 0) ? 0 : !(mv.has_shuffle && mv.shuffle);
            ha_val = cJSON_CreateString(on ? "on" : "off");
        } else if (ctl == MC_REPEAT) {
            const char *rv = "one";
            if (rr.value == 0) rv = "off";
            else if (rr.value == 1) rv = "one";
            else if (rr.value == 2) rv = "all";
            else if (mv.repeat == 1) rv = "one";
            else if (mv.repeat == 2) rv = "all";
            else if (mv.repeat == 3) rv = "off";
            ha_val = cJSON_CreateString(rv);
        }
        config_store_release(&dsnap);

        ha_send_ctx_t hctx;
        ha_ctx_init(&hctx, mctx->origin);
        hctx.route = mctx->route;
        hctx.mqtt_login = mctx->mqtt_login;
        hctx.slot = mctx->slot;
        hctx.button = mctx->button;
        hctx.request_id = mctx->request_id;
        hctx.value = ha_val;
        if (!is_live && btn_act == HW_BTN_ACTION_TAP) {
            hctx.wait = mctx->wait;
            hctx.done = mctx->done;
            hctx.done_arg = mctx->done_arg;
        } else {
            hctx.wait = HA_WAIT_NONE;
        }
        ha_send_ctx_t *hprev = ha_ctx_push(&hctx);
        g_live_remote_key = is_live;
        int rc = is_live
            ? hw_device_command_send_ref(target, 1,
                                         ha_cmd_id[0] ? ha_cmd_id : NULL,
                                         ha_cmd_name[0] ? ha_cmd_name : NULL,
                                         NULL, NULL, btn_act, HW_VALUE_NONE)
            : hw_device_command_send_api_ref(target, 1,
                                             ha_cmd_id[0] ? ha_cmd_id : NULL,
                                             ha_cmd_name[0] ? ha_cmd_name : NULL,
                                             NULL, NULL, btn_act, HW_VALUE_NONE);
        g_live_remote_key = 0;
        ha_ctx_pop(hprev);
        cJSON_Delete(ha_val);

        if (rc == 0 && hctx.waiting) {
            if (hctx.wait == HA_WAIT_CALLBACK) {
                mctx->waiting = 1;
                return 200;
            }
            if (hctx.wait == HA_WAIT_REST) {
                char err[160];
                err[0] = '\0';
                int ha_code = ha_command_wait(hctx.waiter, err, sizeof(err));
                if (ha_code != 200) {
                    const char *msg = ha_code == 504 ? "Home Assistant did not answer"
                                    : ha_code == 503 ? HW_ERR_HA_NO_BRIDGE_TEXT
                                    : err[0] ? err : "Home Assistant refused the command";
                    *out_resp = json_err_obj(msg);
                    return ha_code;
                }
            }
        } else if (rc != 0) {
            const char *ha_text = NULL;
            int ha_code = hw_send_result_http(rc, &ha_text);
            if (ha_text) {
                *out_resp = json_err_obj(ha_text);
                return ha_code;
            }
            if (rc == HW_ERR_VALUE_RANGE) {
                *out_resp = json_err_obj("value out of range");
                return 400;
            }
            *out_resp = json_err_obj("failed to send media control");
            return 503;
        }
    } else if (rr.kind == NP_ROUTE_PLAIN_CMD) {
        /* Fix 10: preserve press/hold/release action for held volume keys. */
        config_store_release(&dsnap);
        ha_send_ctx_t hctx;
        ha_ctx_init(&hctx, mctx->origin);
        hctx.route = mctx->route;
        hctx.mqtt_login = mctx->mqtt_login;
        hctx.slot = mctx->slot;
        hctx.button = mctx->button;
        hctx.request_id = mctx->request_id;
        ha_send_ctx_t *hprev = ha_ctx_push(&hctx);
        g_live_remote_key = is_live;
        int rc = hw_device_command_send_action(target, 1, plain_cmd, btn_act);
        g_live_remote_key = 0;
        ha_ctx_pop(hprev);
        if (rc != 0) {
            *out_resp = json_err_obj("failed to send media control");
            return 503;
        }
    } else {
        config_store_release(&dsnap);
        *out_resp = json_err_obj("failed to send media control");
        return 503;
    }

    cJSON *ok = cJSON_CreateObject();
    if (ok) {
        cJSON_AddBoolToObject(ok, "ok", 1);
        cJSON_AddStringToObject(ok, "device", target);
        cJSON_AddStringToObject(ok, "control", ctl_name);
    }
    *out_resp = ok;
    return 200;
}

int http_api_media_control_exec(const cJSON *params, cJSON **out_resp) {
    media_control_ctx_t mctx;
    init_default_mctx(&mctx);
    return http_api_media_control_exec_ctx(params, &mctx, out_resp);
}

int http_api_media_handle(int client_fd, const char *method, const char *clean_path,
                          const char *query, const char *body, const char *req) {
    (void)query;
    (void)req;

    if (strcmp(clean_path, "/api/media/now-playing") == 0 && strcmp(method, "GET") == 0) {
        long long now = media_mono_ms();
        cJSON *resp = build_now_playing_json(now, NULL, NULL, NULL, NULL);
        if (!resp) {
            send_json_error(client_fd, 500, "out of memory");
            close(client_fd);
            return 1;
        }
        send_cjson_resp(client_fd, 200, resp);
        cJSON_Delete(resp);
        close(client_fd);
        return 1;
    }

    if (strncmp(clean_path, "/api/media/cover/", 17) == 0 && strcmp(method, "GET") == 0) {
        const char *hash = clean_path + 17;
        char path[320];
        if (media_cover_open_path(hash, path, sizeof(path)) != 0) {
            send_json_error(client_fd, 404, "cover not found");
            close(client_fd);
            return 1;
        }
        int fd = open(path, O_RDONLY);
        struct stat st;
        if (fd < 0 || fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0 ||
            st.st_size > 16384) {
            if (fd >= 0) close(fd);
            send_json_error(client_fd, 404, "cover not found");
            close(client_fd);
            return 1;
        }
        unsigned char *buf = (unsigned char *)malloc((size_t)st.st_size);
        if (!buf) {
            close(fd);
            send_json_error(client_fd, 500, "out of memory");
            close(client_fd);
            return 1;
        }
        size_t sz = (size_t)st.st_size, off = 0;
        int ok = 1;
        while (off < sz) {
            ssize_t r = read(fd, buf + off, sz - off);
            if (r <= 0) {
                if (r < 0 && errno == EINTR) continue;
                ok = 0;
                break;
            }
            off += (size_t)r;
        }
        close(fd);
        if (!ok) {
            free(buf);
            send_json_error(client_fd, 404, "cover not found");
            close(client_fd);
            return 1;
        }
        char hdr[256];
        int hlen = snprintf(hdr, sizeof(hdr),
                            "HTTP/1.1 200 OK\r\n"
                            "Content-Type: image/png\r\n"
                            "Content-Length: %zu\r\n"
                            "Cache-Control: private, max-age=86400\r\n"
                            "Connection: close\r\n\r\n",
                            sz);
        if (hlen > 0 && http_send_all(client_fd, hdr, (size_t)hlen) == 0) {
            (void)http_send_all(client_fd, buf, sz);
        }
        free(buf);
        close(client_fd);
        return 1;
    }

    if (strcmp(clean_path, "/api/media/control") == 0 && strcmp(method, "POST") == 0) {
        cJSON *params = (body && body[0]) ? cJSON_Parse(body) : NULL;
        media_control_ctx_t mctx;
        init_default_mctx(&mctx);
        mctx.wait = HA_WAIT_REST;
        char cip[64] = {0};
        get_client_ip(client_fd, cip, sizeof(cip));
        int loopback = strcmp(cip, "127.0.0.1") == 0 || strcmp(cip, "::1") == 0 ||
                       strcmp(cip, "::ffff:127.0.0.1") == 0;
        if (loopback && cJSON_IsObject(params)) {
            const char *orig = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(params, "origin"));
            if (orig && orig[0]) {
                mctx.origin = ha_origin_from_name(orig);
                if (mctx.origin == HA_ORIGIN_REMOTE || mctx.origin == HA_ORIGIN_BT_REMOTE) {
                    mctx.wait = HA_WAIT_NONE;
                }
            }
            const cJSON *jslot = cJSON_GetObjectItemCaseSensitive(params, "slot");
            if (cJSON_IsNumber(jslot) && jslot->valueint > 0) mctx.slot = jslot->valueint;
        }
        cJSON *resp = NULL;
        int code = http_api_media_control_exec_ctx(params, &mctx, &resp);
        cJSON_Delete(params);
        if (resp) send_cjson_resp(client_fd, code, resp);
        else send_json_error(client_fd, code, "error");
        cJSON_Delete(resp);
        close(client_fd);
        return 1;
    }

    if (strcmp(clean_path, "/api/rf/media-watch") == 0 && strcmp(method, "POST") == 0) {
        char cip[64] = {0};
        get_client_ip(client_fd, cip, sizeof(cip));
        if (strcmp(cip, "127.0.0.1") != 0 && strcmp(cip, "::1") != 0 && strcmp(cip, "::ffff:127.0.0.1") != 0) {
            send_json_error(client_fd, 403, "loopback only");
            close(client_fd);
            return 1;
        }
        cJSON *obj = (body && body[0]) ? cJSON_Parse(body) : NULL;
        const cJSON *js = obj ? cJSON_GetObjectItemCaseSensitive(obj, "slots") : NULL;
        if (!cJSON_IsArray(js)) {
            cJSON_Delete(obj);
            send_json_error(client_fd, 400, "slots array required");
            close(client_fd);
            return 1;
        }
        int slots[NP_MAX_SLOTS];
        int n = 0;
        const cJSON *it = NULL;
        cJSON_ArrayForEach(it, js) {
            if (n < NP_MAX_SLOTS && cJSON_IsNumber(it)) slots[n++] = it->valueint;
        }
        cJSON_Delete(obj);
        pthread_mutex_lock(&g_media_lock);
        media_ensure_init_locked();
        np_watch_set_slots(&g_watch, slots, n);
        pthread_mutex_unlock(&g_media_lock);
        cJSON *resp = cJSON_CreateObject();
        if (resp) cJSON_AddBoolToObject(resp, "ok", 1);
        send_cjson_resp(client_fd, 200, resp);
        cJSON_Delete(resp);
        close(client_fd);
        return 1;
    }

    return 0;
}

void http_api_media_ws_watch(int fd, int active, const char *device) {
    long long now = media_mono_ms();
    pthread_mutex_lock(&g_media_lock);
    media_ensure_init_locked();
    np_watch_ws_set(&g_watch, fd, active, device, now);
    pthread_mutex_unlock(&g_media_lock);
}

void http_api_media_ws_close(int fd) {
    pthread_mutex_lock(&g_media_lock);
    if (g_media_inited) np_watch_ws_close(&g_watch, fd);
    pthread_mutex_unlock(&g_media_lock);
}

void http_api_media_on_key_press(void) {
    long long now = media_mono_ms();
    pthread_mutex_lock(&g_media_lock);
    media_ensure_init_locked();
    np_watch_key_press(&g_watch, now);
    pthread_mutex_unlock(&g_media_lock);
}

void http_api_media_on_activity_change(int running, int disabled) {
    media_wait_done_fn drop_done = NULL;
    void *drop_arg = NULL;
    pthread_mutex_lock(&g_media_lock);
    media_ensure_init_locked();
    np_watch_set_activity(&g_watch, running, disabled);
    np_hold_clear(&g_hold);
    np_wait_key_cancel(&g_wait_key);
    g_wait_button[0] = '\0';
    g_wait_is_blocking = 0;
    drop_done = g_wait_done;
    drop_arg = g_wait_done_arg;
    g_wait_done = NULL;
    g_wait_done_arg = NULL;
    pthread_cond_broadcast(&g_wait_cond);
    pthread_mutex_unlock(&g_media_lock);
    if (drop_done) drop_done(drop_arg, MEDIA_KEY_DROPPED, NULL, NULL);
}

static int is_media_hard_key(const char *btn) {
    static const char *const keys[] = {
        "Play", "Pause", "Stop", "SkipForward", "SkipBackward",
        "FastForward", "Rewind", "VolumeUp", "VolumeDown", "VolumeMute", "Mute", NULL
    };
    if (!btn) return 0;
    for (int i = 0; keys[i]; i++) {
        if (strcmp(btn, keys[i]) == 0) return 1;
    }
    return 0;
}

/* Fix 4: full hard-key mapping including Play->PlayPause, Pause->PlayPause, FastForward/Rewind
 * SeekTo ±10 s (with 3 s seek memory), and VolumeMute alias for Mute. */
static int resolve_unbound_key(const char *btn, const char *dev_id,
                               int playing, uint32_t controls_mask,
                               int has_elapsed, int elapsed, long long elapsed_mono_ms,
                               int has_duration, int duration, long long now_ms,
                               int *out_ctl, int *out_has_val, int *out_val) {
    if (!btn || !out_ctl || !out_has_val || !out_val) return 0;
    /* Section 3: unbound keys route to the media device only while playing or paused. */
    if (playing != 1 && playing != 2) return 0;
    *out_has_val = 0;
    *out_val = -1;

    if (strcmp(btn, "Play") == 0) {
        if (controls_mask & MC_BIT(MC_PLAY)) { *out_ctl = MC_PLAY; return 1; }
        if (playing == 2 && (controls_mask & MC_BIT(MC_PLAY_PAUSE))) { *out_ctl = MC_PLAY_PAUSE; return 1; }
        return 0;
    }
    if (strcmp(btn, "Pause") == 0) {
        if (controls_mask & MC_BIT(MC_PAUSE)) { *out_ctl = MC_PAUSE; return 1; }
        if (playing == 1 && (controls_mask & MC_BIT(MC_PLAY_PAUSE))) { *out_ctl = MC_PLAY_PAUSE; return 1; }
        return 0;
    }
    if (strcmp(btn, "Stop") == 0) {
        if (controls_mask & MC_BIT(MC_STOP)) { *out_ctl = MC_STOP; return 1; }
        return 0;
    }
    if (strcmp(btn, "SkipForward") == 0) {
        if (controls_mask & MC_BIT(MC_NEXT)) { *out_ctl = MC_NEXT; return 1; }
        return 0;
    }
    if (strcmp(btn, "SkipBackward") == 0) {
        if (controls_mask & MC_BIT(MC_PREVIOUS)) { *out_ctl = MC_PREVIOUS; return 1; }
        return 0;
    }
    if (strcmp(btn, "FastForward") == 0 || strcmp(btn, "Rewind") == 0) {
        if (!(controls_mask & MC_BIT(MC_SEEK_TO)) || !has_elapsed) return 0;
        if (has_duration && duration <= 0) return 0;
        int base = calc_position(playing, 1, elapsed, elapsed_mono_ms, has_duration, duration, now_ms);
        pthread_mutex_lock(&g_media_lock);
        if (dev_id && strcmp(g_last_seek_dev, dev_id) == 0 && (now_ms - g_last_seek_ms) <= 3000LL) {
            base = g_last_seek_pos;
        }
        pthread_mutex_unlock(&g_media_lock);
        int delta = (strcmp(btn, "FastForward") == 0) ? 10 : -10;
        int next = base + delta;
        if (next < 0) next = 0;
        if (has_duration && duration > 0 && next > duration) next = duration;
        *out_ctl = MC_SEEK_TO;
        *out_has_val = 1;
        *out_val = next;
        return 1;
    }
    if (strcmp(btn, "VolumeUp") == 0) {
        if (controls_mask & MC_BIT(MC_VOLUME_UP)) { *out_ctl = MC_VOLUME_UP; return 1; }
        return 0;
    }
    if (strcmp(btn, "VolumeDown") == 0) {
        if (controls_mask & MC_BIT(MC_VOLUME_DOWN)) { *out_ctl = MC_VOLUME_DOWN; return 1; }
        return 0;
    }
    if (strcmp(btn, "VolumeMute") == 0 || strcmp(btn, "Mute") == 0) {
        if (controls_mask & MC_BIT(MC_MUTE)) { *out_ctl = MC_MUTE; return 1; }
        return 0;
    }
    return 0;
}

static int dispatch_media_key(const char *dev_id, const char *button, const char *action_str,
                              int ctl, int has_val, int val,
                              int origin, int mqtt_login, int slot, long long now_ms,
                              int ignore_controls,
                              char *out_device, size_t dev_sz, const char **out_control) {
    const char *cname = media_control_name(ctl);
    const char *eff_act = (action_str && action_str[0]) ? action_str : "tap";
    if (!media_control_holdable(ctl) && (strcmp(eff_act, "hold") == 0 || strcmp(eff_act, "release") == 0)) {
        return MEDIA_KEY_UNBOUND;
    }
    cJSON *p = cJSON_CreateObject();
    if (!p) return MEDIA_KEY_UNBOUND;
    cJSON_AddStringToObject(p, "device", dev_id);
    cJSON_AddStringToObject(p, "control", cname);
    if (has_val) cJSON_AddNumberToObject(p, "value", (double)val);
    cJSON_AddStringToObject(p, "action", eff_act);
    if (origin == HA_ORIGIN_REMOTE || origin == HA_ORIGIN_BT_REMOTE) {
        cJSON_AddBoolToObject(p, "live", 1);
    }

    media_control_ctx_t mctx;
    init_default_mctx(&mctx);
    mctx.origin = origin;
    mctx.route = (origin == HA_ORIGIN_MQTT) ? HA_ORIGIN_MQTT : HA_ORIGIN_API;
    mctx.mqtt_login = mqtt_login;
    mctx.slot = slot;
    mctx.button = button;
    mctx.action_from_cmd_action = 0;
    mctx.ignore_controls = ignore_controls;
    mctx.wait = HA_WAIT_NONE;

    cJSON *resp = NULL;
    int code = http_api_media_control_exec_ctx(p, &mctx, &resp);
    cJSON_Delete(p);
    cJSON_Delete(resp);
    if (code == 200) {
        if (ctl == MC_SEEK_TO && has_val) {
            pthread_mutex_lock(&g_media_lock);
            snprintf(g_last_seek_dev, sizeof(g_last_seek_dev), "%s", dev_id);
            g_last_seek_ms = now_ms;
            g_last_seek_pos = val;
            pthread_mutex_unlock(&g_media_lock);
        }
        if (out_device && dev_sz) snprintf(out_device, dev_sz, "%s", dev_id);
        if (out_control) *out_control = cname;
        return MEDIA_KEY_SENT;
    }
    return MEDIA_KEY_UNBOUND;
}

int http_api_media_continue_held_key(int slot, const char *button, const char *action_str,
                                     int origin, int mqtt_login,
                                     char *out_device, size_t dev_sz,
                                     const char **out_control) {
    long long now = media_mono_ms();
    char hdev[64] = {0};
    int hctl = -1;
    if (!held_key_lookup(slot, button, action_str, now, hdev, sizeof(hdev), &hctl)) {
        return MEDIA_KEY_UNBOUND;
    }
    /* A remembered press's release must go out even if controls changed mid-hold. */
    int is_release = (action_str && strcmp(action_str, "release") == 0);
    return dispatch_media_key(hdev, button, action_str, hctl, 0, -1,
                              origin, mqtt_login, slot, now, is_release,
                              out_device, dev_sz, out_control);
}

static int try_unbound_key_impl(const char *button, const char *action_str,
                                int origin, int mqtt_login, int slot,
                                int wait_for_hold, media_wait_done_fn done, void *done_arg,
                                char *out_device, size_t dev_sz,
                                const char **out_control) {
    if (!is_media_hard_key(button)) return MEDIA_KEY_UNBOUND;
    long long now = media_mono_ms();
    if (action_str && (strcmp(action_str, "hold") == 0 || strcmp(action_str, "release") == 0)) {
        int cont = http_api_media_continue_held_key(slot, button, action_str, origin, mqtt_login,
                                                    out_device, dev_sz, out_control);
        if (cont == MEDIA_KEY_SENT) return cont;
    }
    if (action_str && strcmp(action_str, "press") == 0) {
        held_key_clear(slot, button);
    }
    char aid[64], mdev[64], dids[32][64];
    const char *dptrs[32];
    int nd = 0;
    if (!read_active_activity(aid, sizeof(aid), mdev, sizeof(mdev), dids, dptrs, 32, &nd) ||
        strcmp(mdev, "none") == 0) {
        return MEDIA_KEY_UNBOUND;
    }
    ds_np_hold_t ov;
    pthread_mutex_lock(&g_media_lock);
    media_ensure_init_locked();
    build_hold_overlay_locked(&ov);
    pthread_mutex_unlock(&g_media_lock);

    ds_np_sel_t sel;
    if (!device_state_select_now_playing(mdev, dptrs, nd, &ov, &sel)) return MEDIA_KEY_UNBOUND;

    ds_media_view_t mv;
    if (!device_state_get_media_view(sel.device, &mv)) return MEDIA_KEY_UNBOUND;

    if (sel.from_hold && (mv.playing == 0 || !mv.controls_known)) {
        /* Held session awaiting fresh report (Section 5, up to 3 s). */
        media_wait_done_fn prev_done = NULL;
        void *prev_arg = NULL;
        pthread_mutex_lock(&g_media_lock);
        prev_done = g_wait_done;
        prev_arg = g_wait_done_arg;
        g_wait_done = NULL;
        g_wait_done_arg = NULL;
        unsigned my_seq = np_wait_key_set(&g_wait_key, -1, sel.device, now);
        snprintf(g_wait_button, sizeof(g_wait_button), "%s", button);
        if (done) {
            g_wait_is_blocking = 0;
            g_wait_done = done;
            g_wait_done_arg = done_arg;
            g_wait_origin = origin;
            g_wait_mqtt_login = mqtt_login;
            g_wait_slot = slot;
            pthread_cond_broadcast(&g_wait_cond);
            pthread_mutex_unlock(&g_media_lock);
            if (prev_done) prev_done(prev_arg, MEDIA_KEY_DROPPED, NULL, NULL);
            return MEDIA_KEY_WAITING;
        }
        g_wait_is_blocking = wait_for_hold ? 1 : 0;
        pthread_cond_broadcast(&g_wait_cond);
        if (!wait_for_hold) {
            pthread_mutex_unlock(&g_media_lock);
            if (prev_done) prev_done(prev_arg, MEDIA_KEY_DROPPED, NULL, NULL);
            return MEDIA_KEY_UNBOUND;
        }
        if (prev_done) {
            pthread_mutex_unlock(&g_media_lock);
            prev_done(prev_arg, MEDIA_KEY_DROPPED, NULL, NULL);
            pthread_mutex_lock(&g_media_lock);
        }
        long long deadline = now + NP_KEY_WAIT_MS;
        np_key_status_t final_st = NP_KEY_UNBOUND;
        int rctl = -1, rhas = 0, rval = 0;
        char rdev[64] = {0};
        for (;;) {
            if (g_wait_resolved_seq == my_seq) {
                final_st = g_wait_resolved_status;
                rctl = g_wait_resolved_ctl;
                rhas = g_wait_resolved_has_val;
                rval = g_wait_resolved_val;
                snprintf(rdev, sizeof(rdev), "%s", g_wait_resolved_dev);
                break;
            }
            if (g_wait_key.pending && g_wait_key.seq != my_seq) {
                final_st = NP_KEY_DROPPED;
                break;
            }
            if (!g_wait_key.pending) {
                final_st = NP_KEY_DROPPED;
                break;
            }
            long long cur_ms = media_mono_ms();
            if (cur_ms >= deadline) {
                np_wait_key_cancel(&g_wait_key);
                g_wait_is_blocking = 0;
                final_st = NP_KEY_UNBOUND;
                break;
            }
            long long rem = deadline - cur_ms;
            if (rem > 250) rem = 250;
            struct timespec ts;
            clock_gettime(CLOCK_REALTIME, &ts);
            ts.tv_sec += (time_t)(rem / 1000LL);
            ts.tv_nsec += (long)((rem % 1000LL) * 1000000LL);
            if (ts.tv_nsec >= 1000000000L) {
                ts.tv_sec += 1;
                ts.tv_nsec -= 1000000000L;
            }
            (void)pthread_cond_timedwait(&g_wait_cond, &g_media_lock, &ts);
        }
        if (g_wait_resolved_seq == my_seq) g_wait_is_blocking = 0;
        pthread_mutex_unlock(&g_media_lock);

        if (final_st == NP_KEY_DROPPED) return MEDIA_KEY_DROPPED;
        if (final_st == NP_KEY_SEND && rctl >= 0 && rdev[0]) {
            /* Section 5: a key that waited for a report always fires as one tap (even if pressed). */
            return dispatch_media_key(rdev, button, "tap", rctl, rhas, rval,
                                      origin, mqtt_login, slot, media_mono_ms(), 0,
                                      out_device, dev_sz, out_control);
        }
        return MEDIA_KEY_UNBOUND;
    }

    if (!mv.controls_known) return MEDIA_KEY_UNBOUND;
    int ctl = -1, has_val = 0, val = -1;
    if (!resolve_unbound_key(button, sel.device, mv.playing, mv.controls_mask,
                             mv.has_elapsed, mv.elapsed, mv.elapsed_mono_ms,
                             mv.has_duration, mv.duration, now,
                             &ctl, &has_val, &val)) {
        return MEDIA_KEY_UNBOUND;
    }
    /* Record a holdable press BEFORE dispatch so a release arriving while the press waits on an
     * inter-device gap still finds it; take the record back out if the send fails. */
    unsigned held_seq = 0;
    if (action_str && strcmp(action_str, "press") == 0 && media_control_holdable(ctl)) {
        held_seq = held_key_record(slot, button, sel.device, ctl, now);
    }
    int sent = dispatch_media_key(sel.device, button, action_str, ctl, has_val, val,
                                  origin, mqtt_login, slot, now, 0,
                                  out_device, dev_sz, out_control);
    if (held_seq && sent != MEDIA_KEY_SENT) {
        held_key_clear_if_seq(slot, button, held_seq);
    }
    return sent;
}

int http_api_media_try_unbound_key_ex(const char *button, const char *action_str,
                                      int origin, int mqtt_login, int slot, int wait_for_hold,
                                      char *out_device, size_t dev_sz,
                                      const char **out_control) {
    return try_unbound_key_impl(button, action_str, origin, mqtt_login, slot,
                                wait_for_hold, NULL, NULL,
                                out_device, dev_sz, out_control);
}

int http_api_media_try_unbound_key_async(const char *button, const char *action_str,
                                         int origin, int mqtt_login, int slot,
                                         media_wait_done_fn done, void *done_arg,
                                         char *out_device, size_t dev_sz,
                                         const char **out_control) {
    return try_unbound_key_impl(button, action_str, origin, mqtt_login, slot,
                                0, done, done_arg,
                                out_device, dev_sz, out_control);
}

int http_api_media_try_unbound_key(const char *button, const char *action_str,
                                   char *out_device, size_t dev_sz,
                                   const char **out_control) {
    return http_api_media_try_unbound_key_ex(button, action_str, HA_ORIGIN_API, 0, 0, 0,
                                             out_device, dev_sz, out_control);
}

void http_api_media_augment_activity_keys(cJSON *res, const char *activity, int detail) {
    if (!cJSON_IsObject(res)) return;
    char aid[64], mdev[64], dids[32][64];
    const char *dptrs[32];
    int nd = 0;
    if (!read_active_activity(aid, sizeof(aid), mdev, sizeof(mdev), dids, dptrs, 32, &nd) ||
        strcmp(mdev, "none") == 0) {
        return;
    }
    if (activity && activity[0] && strcmp(activity, aid) != 0) return;

    ds_np_hold_t ov;
    np_hold_t hold_copy;
    pthread_mutex_lock(&g_media_lock);
    media_ensure_init_locked();
    build_hold_overlay_locked(&ov);
    hold_copy = g_hold;
    pthread_mutex_unlock(&g_media_lock);

    ds_np_sel_t sel;
    if (!device_state_select_now_playing(mdev, dptrs, nd, &ov, &sel)) return;

    ds_media_view_t mv;
    if (!device_state_get_media_view(sel.device, &mv)) return;
    int is_held = sel.from_hold && hold_copy.active && strcmp(hold_copy.device, sel.device) == 0;
    int playing = is_held ? hold_copy.playing : mv.playing;
    int controls_known = mv.controls_known ? 1 : (is_held && hold_copy.has_controls);
    uint32_t mask = mv.controls_known ? mv.controls_mask : (is_held ? hold_copy.controls : 0);
    int has_elapsed = mv.has_elapsed ? 1 : (is_held && hold_copy.has_elapsed);
    int elapsed = mv.has_elapsed ? mv.elapsed : hold_copy.elapsed;
    long long ems = mv.has_elapsed ? mv.elapsed_mono_ms : hold_copy.elapsed_ms;
    int has_dur = mv.has_duration ? 1 : (is_held && hold_copy.has_duration);
    int dur = mv.has_duration ? mv.duration : hold_copy.duration;
    if (!controls_known) return;

    cJSON *keys = cJSON_GetObjectItemCaseSensitive(res, "keys");
    if (!cJSON_IsArray(keys)) keys = cJSON_AddArrayToObject(res, "keys");
    cJSON *bindings = detail ? cJSON_GetObjectItemCaseSensitive(res, "bindings") : NULL;
    if (detail && !cJSON_IsObject(bindings)) bindings = cJSON_AddObjectToObject(res, "bindings");

    static const char *const candidates[] = {
        "Play", "Pause", "Stop", "SkipForward", "SkipBackward",
        "FastForward", "Rewind", "VolumeUp", "VolumeDown", "VolumeMute", NULL
    };
    long long now = media_mono_ms();
    for (int i = 0; candidates[i]; i++) {
        const char *k = candidates[i];
        int exists = 0;
        const cJSON *ki = NULL;
        cJSON_ArrayForEach(ki, keys) {
            if (cJSON_IsString(ki) && ki->valuestring && strcmp(ki->valuestring, k) == 0) {
                exists = 1;
                break;
            }
        }
        if (exists) continue;
        int ctl = -1, has_val = 0, val = -1;
        if (!resolve_unbound_key(k, sel.device, playing, mask, has_elapsed, elapsed, ems,
                                 has_dur, dur, now, &ctl, &has_val, &val)) {
            continue;
        }
        cJSON_AddItemToArray(keys, cJSON_CreateString(k));
        if (detail && bindings) {
            cJSON *b = cJSON_CreateObject();
            if (b) {
                cJSON_AddStringToObject(b, "kind", "media_control");
                cJSON_AddStringToObject(b, "deviceId", sel.device);
                cJSON_AddStringToObject(b, "command", media_control_name(ctl));
                cJSON_AddItemToObject(bindings, k, b);
            }
        }
    }
}

void http_api_media_tick(void) {
    char aid[64], mdev[64], dids[32][64];
    const char *dptrs[32];
    int nd = 0;
    int running = read_active_activity(aid, sizeof(aid), mdev, sizeof(mdev), dids, dptrs, 32, &nd);
    int disabled = running && strcmp(mdev, "none") == 0;
    long long now = media_mono_ms();

    int send_watch = 0, watch_active = 0;
    int fire_ctl = -1, fire_has_val = 0, fire_val = -1;
    char fire_dev[64] = {0}, fire_btn[64] = {0};
    media_wait_done_fn act_drop_done = NULL;
    void *act_drop_arg = NULL;
    media_wait_done_fn async_done = NULL;
    void *async_arg = NULL;
    int async_origin = HA_ORIGIN_REMOTE;
    int async_mqtt_login = 0;
    int async_slot = 0;

    pthread_mutex_lock(&g_media_lock);
    media_ensure_init_locked();
    if (strcmp(aid, g_last_activity) != 0) {
        snprintf(g_last_activity, sizeof(g_last_activity), "%s", aid);
        snprintf(g_last_media_dev, sizeof(g_last_media_dev), "%s", mdev);
        np_watch_set_activity(&g_watch, running, disabled);
        np_hold_clear(&g_hold);
        np_wait_key_cancel(&g_wait_key);
        g_wait_button[0] = '\0';
        g_wait_is_blocking = 0;
        act_drop_done = g_wait_done;
        act_drop_arg = g_wait_done_arg;
        g_wait_done = NULL;
        g_wait_done_arg = NULL;
        pthread_cond_broadcast(&g_wait_cond);
    } else if (strcmp(mdev, g_last_media_dev) != 0) {
        /* Point 13: mediaDevice changed on the running activity. */
        snprintf(g_last_media_dev, sizeof(g_last_media_dev), "%s", mdev);
        np_watch_set_activity(&g_watch, running, disabled);
    }
    int prev_active = g_watch.active;
    send_watch = np_watch_tick(&g_watch, now, &watch_active);
    if (watch_active != prev_active) {
        np_hold_on_watch_change(&g_hold, watch_active, now);
    }
    (void)np_hold_tick(&g_hold, now);
    pthread_mutex_unlock(&g_media_lock);

    /* Update held session state from the active media_source plugin (Section 5). */
    if (running && !disabled) {
        ds_np_hold_t ov;
        pthread_mutex_lock(&g_media_lock);
        build_hold_overlay_locked(&ov);
        pthread_mutex_unlock(&g_media_lock);
        ds_np_sel_t sel;
        if (device_state_select_now_playing(mdev, dptrs, nd, &ov, &sel)) {
            ds_media_view_t mv;
            if (device_state_get_media_view(sel.device, &mv) &&
                mv.source == STATE_SRC_PLUGIN && mv.plugin[0] &&
                plugin_mgr_is_media_source(mv.plugin)) {
                pthread_mutex_lock(&g_media_lock);
                if (mv.playing == 1 || mv.playing == 2) {
                    np_hold_save(&g_hold, sel.device, mv.playing,
                                 mv.title, mv.artist, mv.album, mv.app,
                                 mv.has_elapsed, mv.elapsed, mv.elapsed_mono_ms, mv.elapsed_wall_ms,
                                 mv.has_duration, mv.duration,
                                 mv.has_shuffle, mv.shuffle,
                                 mv.has_repeat, mv.repeat,
                                 mv.controls_known, mv.controls_mask,
                                 mv.cover_hash);
                } else {
                    (void)np_hold_on_report(&g_hold, sel.device, mv.available, mv.playing,
                                            watch_active, now);
                }
                pthread_mutex_unlock(&g_media_lock);
            } else {
                /* Section 5: selecting a different (non-media_source) device ends any held session. */
                pthread_mutex_lock(&g_media_lock);
                if (g_hold.active && strcmp(g_hold.device, sel.device) != 0) {
                    np_hold_clear(&g_hold);
                }
                pthread_mutex_unlock(&g_media_lock);
            }
        } else {
            pthread_mutex_lock(&g_media_lock);
            if (g_hold.active) {
                char hdev[64];
                snprintf(hdev, sizeof(hdev), "%s", g_hold.device);
                pthread_mutex_unlock(&g_media_lock);
                ds_media_view_t mv;
                int ok = device_state_get_media_view(hdev, &mv);
                pthread_mutex_lock(&g_media_lock);
                (void)np_hold_on_report(&g_hold, hdev, ok ? mv.available : 0,
                                        ok ? mv.playing : 0, watch_active, now);
            }
            pthread_mutex_unlock(&g_media_lock);
        }
    }

    pthread_mutex_lock(&g_media_lock);
    if (g_wait_key.pending) {
        char wdev[64];
        char wbtn[64];
        unsigned wseq = g_wait_key.seq;
        long long wdeadline = g_wait_key.deadline_ms;
        int wblocking = g_wait_is_blocking;
        snprintf(wdev, sizeof(wdev), "%s", g_wait_key.device);
        snprintf(wbtn, sizeof(wbtn), "%s", g_wait_button);
        pthread_mutex_unlock(&g_media_lock);

        ds_media_view_t mv;
        int have_mv = device_state_get_media_view(wdev, &mv);
        int decided_idle = have_mv && (!mv.available || mv.playing == 3);
        int got = decided_idle || (have_mv && (mv.playing == 1 || mv.playing == 2) && mv.controls_known);
        int rctl = -1, rhas = 0, rval = -1;
        int resolved = got && !decided_idle &&
                       resolve_unbound_key(wbtn, wdev, mv.playing, mv.controls_mask,
                                           mv.has_elapsed, mv.elapsed, mv.elapsed_mono_ms,
                                           mv.has_duration, mv.duration, now,
                                           &rctl, &rhas, &rval);

        pthread_mutex_lock(&g_media_lock);
        if (g_wait_key.pending && g_wait_key.seq == wseq) {
            if (got) {
                np_wait_key_cancel(&g_wait_key);
                g_wait_resolved_seq = wseq;
                g_wait_resolved_status = resolved ? NP_KEY_SEND : NP_KEY_UNBOUND;
                snprintf(g_wait_resolved_dev, sizeof(g_wait_resolved_dev), "%s", wdev);
                g_wait_resolved_ctl = rctl;
                g_wait_resolved_has_val = rhas;
                g_wait_resolved_val = rval;
                async_done = g_wait_done;
                async_arg = g_wait_done_arg;
                async_origin = g_wait_origin;
                async_mqtt_login = g_wait_mqtt_login;
                async_slot = g_wait_slot;
                g_wait_done = NULL;
                g_wait_done_arg = NULL;
                pthread_cond_broadcast(&g_wait_cond);
                if (resolved && !wblocking) {
                    fire_ctl = rctl;
                    fire_has_val = rhas;
                    fire_val = rval;
                    snprintf(fire_dev, sizeof(fire_dev), "%s", wdev);
                    snprintf(fire_btn, sizeof(fire_btn), "%s", wbtn);
                }
            } else if (now >= wdeadline) {
                np_wait_key_cancel(&g_wait_key);
                g_wait_resolved_seq = wseq;
                g_wait_resolved_status = NP_KEY_UNBOUND;
                async_done = g_wait_done;
                async_arg = g_wait_done_arg;
                async_origin = g_wait_origin;
                async_mqtt_login = g_wait_mqtt_login;
                async_slot = g_wait_slot;
                g_wait_done = NULL;
                g_wait_done_arg = NULL;
                pthread_cond_broadcast(&g_wait_cond);
            }
        }
    }
    pthread_mutex_unlock(&g_media_lock);

    if (act_drop_done) act_drop_done(act_drop_arg, MEDIA_KEY_DROPPED, NULL, NULL);

    char ws_devs[NP_MAX_WS_WATCHERS][64];
    int nws = 0;
    char hold_hash[MEDIA_COVER_HASH_LEN + 1] = {0};
    pthread_mutex_lock(&g_media_lock);
    for (int i = 0; i < NP_MAX_WS_WATCHERS && nws < NP_MAX_WS_WATCHERS; i++) {
        if (g_watch.ws[i].fd >= 0 && g_watch.ws[i].device[0]) {
            snprintf(ws_devs[nws++], 64, "%s", g_watch.ws[i].device);
        }
    }
    if (g_hold.active && g_hold.cover_hash[0]) {
        snprintf(hold_hash, sizeof(hold_hash), "%s", g_hold.cover_hash);
    }
    pthread_mutex_unlock(&g_media_lock);

    const char *watch_devs[32 + NP_MAX_WS_WATCHERS];
    int nw = 0;
    if (running && !disabled) {
        if (mdev[0]) {
            watch_devs[nw++] = mdev;
        } else {
            for (int i = 0; i < nd && nw < 32; i++) watch_devs[nw++] = dptrs[i];
        }
    }
    for (int i = 0; i < nws && nw < 32 + NP_MAX_WS_WATCHERS; i++) {
        int dup = 0;
        for (int j = 0; j < nw; j++) {
            if (strcmp(watch_devs[j], ws_devs[i]) == 0) { dup = 1; break; }
        }
        if (!dup) watch_devs[nw++] = ws_devs[i];
    }

    char cur_key[512];
    size_t off = (size_t)snprintf(cur_key, sizeof(cur_key), "%d:", watch_active);
    for (int i = 0; i < nw && off + 2 < sizeof(cur_key); i++) {
        off += (size_t)snprintf(cur_key + off, sizeof(cur_key) - off, "%s,", watch_devs[i]);
    }
    pthread_mutex_lock(&g_media_lock);
    if (watch_active && strcmp(cur_key, g_last_watch_devs) != 0) send_watch = 1;
    if (send_watch) snprintf(g_last_watch_devs, sizeof(g_last_watch_devs), "%s", cur_key);
    pthread_mutex_unlock(&g_media_lock);

    if (send_watch) {
        send_watch_datagrams(watch_active, watch_devs, nw);
    }
    media_cover_tick(watch_active, watch_devs, nw, hold_hash);
    maybe_sync_hub_rf(now);

    if (async_done) {
        if (fire_ctl >= 0 && fire_dev[0]) {
            char out_dev[64] = {0};
            const char *out_ctl = NULL;
            int sent = dispatch_media_key(fire_dev, fire_btn, "tap", fire_ctl, fire_has_val, fire_val,
                                          async_origin, async_mqtt_login, async_slot, now, 0,
                                          out_dev, sizeof(out_dev), &out_ctl);
            async_done(async_arg, sent, out_dev, out_ctl);
        } else {
            async_done(async_arg, MEDIA_KEY_UNBOUND, NULL, NULL);
        }
    } else if (fire_ctl >= 0 && fire_dev[0]) {
        (void)dispatch_media_key(fire_dev, fire_btn, "tap", fire_ctl, fire_has_val, fire_val,
                                 HA_ORIGIN_REMOTE, 0, 0, now, 0, NULL, 0, NULL);
    }
}

#endif /* HARMONY_NOW_PLAYING_V2 */
