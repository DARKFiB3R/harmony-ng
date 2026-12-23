#define _GNU_SOURCE
#include "remote_automation.h"
#include "remote_automation_protocol.h"
#include "remote_state.h"
#include "remote_power.h"
#include "remote_ui.h"
#include "remote_ui_scroll.h"
#include "remote_transition.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static int listener = -1, client = -1;
static bool touch_grabbed, buttons_grabbed;
static uint64_t lease_deadline;
static void (*cancel_input)(bool touch, int key);
static int jump_target;

enum action_kind { ACTION_NONE, ACTION_TOUCH, ACTION_KEY };
static struct {
    enum action_kind kind;
    int x1, y1, x2, y2, key;
    int down_x, down_y, up_x, up_y;
    unsigned downs, ups, frames, expected_frames;
    bool mismatch, finishing, rf_allowed;
    uint64_t finish_deadline;
} action;

static bool capacitive_key(int code) {
    return code == 102 || code == 364;
}

static bool busy(void) {
    return g_is_switching_activity || g_is_syncing_config || g_is_ota_updating;
}

static bool settled(void) {
    return !g_touch_is_down && !ui_scroll_active() && !transition_active() && !g_screen_dirty;
}

static bool ready(void) {
    return g_screen_on && !g_screen_fading_out && !busy() && settled();
}

static const char *view_name(void) {
    static const char *const names[] = {
        "activities", "activity_commands", "settings", "pairing", "not_paired",
        "devices", "numpad", "favorites", "gestures"
    };
    return (unsigned)g_current_view < sizeof(names) / sizeof(names[0]) ? names[g_current_view] : "unknown";
}

static const char *settings_name(void) {
    static const char *const names[] = {
        "categories", "preferences", "display", "controls", "power", "system", "update",
        "factory_reset", "reboot", "suspend", "theme_schedule", "theme_picker", "theme_times"
    };
    return (unsigned)g_settings_subview < sizeof(names) / sizeof(names[0]) ? names[g_settings_subview] : "unknown";
}

#define JSON_BOOL(v) ((v) ? "true" : "false")

static bool reply(bool ok, const char *status) {
    char response[REMOTE_AUTOMATION_REPLY_MAX];
    int len = snprintf(response, sizeof(response),
        "{\"ok\":%s,\"status\":\"%s\",\"pid\":%ld,\"grabbed\":%s,"
        "\"ready\":%s,\"settled\":%s,\"busy\":%s,\"screen_on\":%s,"
        "\"touch_enabled\":%s,\"capacitive_enabled\":%s,"
        "\"view\":\"%s\",\"settings_page\":\"%s\",\"menu\":%s,\"menu_selection\":%d,"
        "\"selected_activity\":%d,\"selected_device\":%d,\"selected_command\":%d,"
        "\"settings_selection\":%d,\"local_focus\":%s,\"list_offset\":%d,\"home_offset\":%d,\"jump_target\":%d,"
        "\"receipt\":{\"downs\":%u,\"ups\":%u,\"frames\":%u,\"expected_frames\":%u,"
        "\"down\":[%d,%d],\"up\":[%d,%d],\"key\":%d,\"mismatch\":%s}}",
        JSON_BOOL(ok), status, (long)getpid(), JSON_BOOL(touch_grabbed && buttons_grabbed),
        JSON_BOOL(ready()), JSON_BOOL(settled()), JSON_BOOL(busy()), JSON_BOOL(g_screen_on),
        JSON_BOOL(g_touch_enabled), JSON_BOOL(g_cap_buttons_enabled),
        view_name(), settings_name(), JSON_BOOL(g_menu_open), g_menu_sel,
        g_selected_activity, g_browse_dev, g_selected_device_cmd,
        g_settings_subview == SETTINGS_VIEW_CATEGORIES ? g_selected_category : g_selected_sub_item,
        JSON_BOOL(ui_local_focus()),
        list_scroll_offset(), home_scroll_offset(), jump_target, action.downs, action.ups, action.frames,
        action.expected_frames, action.down_x, action.down_y, action.up_x, action.up_y,
        action.key, JSON_BOOL(action.mismatch));
    return len > 0 && (size_t)len < sizeof(response) &&
           send(client, response, (size_t)len, MSG_NOSIGNAL) == len;
}

static bool inputs_idle(void) {
    unsigned char bits[(KEY_MAX + 8) / 8];
    const int fds[] = { g_touch_fd, g_btn_fd };
    if (g_touch_is_down) return false;
    for (unsigned i = 0; i < sizeof(fds) / sizeof(fds[0]); i++) {
        memset(bits, 0, sizeof(bits));
        if (fds[i] < 0 || ioctl(fds[i], EVIOCGKEY(sizeof(bits)), bits) < 0) return false;
        for (unsigned j = 0; j < sizeof(bits); j++) {
            if (bits[j]) return false;
        }
    }
    return true;
}

static bool key_supported(int code) {
    unsigned char bits[(KEY_MAX + 8) / 8] = {0};
    int fd = capacitive_key(code) ? g_touch_fd : g_btn_fd;
    return code >= 0 && code <= KEY_MAX && fd >= 0 &&
           ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(bits)), bits) >= 0 &&
           (bits[code / 8] & (1u << (code % 8)));
}

static bool local_key(int code) {
    if (capacitive_key(code)) return true;
    /* These keys are consumed on both press and release by the local nav path.
     * Menu/Help D-pad presses have a separate release path, so require RF opt-in. */
    bool nav = g_physical_nav_enabled || !g_touch_enabled ||
               g_current_view == VIEW_SETTINGS || g_current_view == VIEW_PAIRING;
    return nav && (code == 74 || code == 78 || code == 148 || code == 149 || code == 202 || code == 203) &&
           !g_menu_open && !ui_help_active() && !ui_sleep_active();
}

static void clear_action(void) {
    memset(&action, 0, sizeof(action));
}

static void release_grabs(void) {
    bool had_grabs = touch_grabbed || buttons_grabbed;
    if (touch_grabbed && ioctl(g_touch_fd, EVIOCGRAB, 0) == 0) touch_grabbed = false;
    if (buttons_grabbed && ioctl(g_btn_fd, EVIOCGRAB, 0) == 0) buttons_grabbed = false;
    g_input_automation_active = false;
    if (had_grabs && !touch_grabbed && !buttons_grabbed)
        printf("[*] UI automation: input devices released\n");
}

/* An abandoned writer can leave an input pressed in the kernel. Cancel the
 * UI's pending action, then release only the input that the controller owned.
 * Drain its pending events while we still own the grab, so a partial touch
 * cannot be interpreted as a fresh tap on disconnect. */
static void cancel_action(void) {
    if (action.kind == ACTION_NONE) return;
    bool touch = action.kind == ACTION_TOUCH;
    int fd = touch || capacitive_key(action.key) ? g_touch_fd : g_btn_fd;
    if (cancel_input) cancel_input(touch, action.key);
    unsigned char bits[(KEY_MAX + 8) / 8] = {0};
    int code = touch ? BTN_TOUCH : action.key;
    bool down = ioctl(fd, EVIOCGKEY(sizeof(bits)), bits) >= 0 &&
                (bits[code / 8] & (1u << (code % 8)));
    struct input_absinfo pressure;
    bool pressured = touch && ioctl(fd, EVIOCGABS(ABS_PRESSURE), &pressure) == 0 && pressure.value > 0;
    if (down || pressured) {
        char path[40];
        snprintf(path, sizeof(path), "/proc/self/fd/%d", fd);
        int writer = open(path, O_WRONLY | O_CLOEXEC | O_NONBLOCK);
        if (writer >= 0) {
            struct input_event events[4] = {0};
            unsigned n = 0;
            if (down) events[n++] = (struct input_event){.type = EV_KEY, .code = code, .value = 0};
            if (touch) {
                events[n++] = (struct input_event){.type = EV_ABS, .code = ABS_PRESSURE};
                events[n++] = (struct input_event){.type = EV_ABS, .code = ABS_TOOL_WIDTH};
            }
            events[n++] = (struct input_event){.type = EV_SYN, .code = SYN_REPORT};
            if (write(writer, events, n * sizeof(events[0])) != (ssize_t)(n * sizeof(events[0])))
                perror("[-] Automation input release");
            close(writer);
        } else {
            perror("[-] Automation input release open");
        }
    }
    struct input_event ev;
    if (fd >= 0) {
        for (unsigned i = 0; i < 256 && read(fd, &ev, sizeof(ev)) == sizeof(ev); i++) {}
    }
    clear_action();
}

static void close_client(void) {
    cancel_action();
    release_grabs();
    if (client >= 0) close(client);
    client = -1;
}

static void respond(bool ok, const char *status) {
    if (!reply(ok, status)) close_client();
}

static void acquire(void) {
    if (touch_grabbed && buttons_grabbed) {
        respond(true, "acquired");
        return;
    }
    if (!inputs_idle()) {
        respond(false, "input_busy");
        return;
    }
    touch_grabbed = ioctl(g_touch_fd, EVIOCGRAB, 1) == 0;
    if (touch_grabbed) buttons_grabbed = ioctl(g_btn_fd, EVIOCGRAB, 1) == 0;
    if (!touch_grabbed || !buttons_grabbed || !inputs_idle()) {
        release_grabs();
        respond(false, "grab_failed");
        return;
    }
    g_input_automation_active = true;
    reset_idle_timer();
    printf("[*] UI automation: input devices grabbed\n");
    respond(true, "acquired");
}

static bool coordinate(int x, int y) {
    return x >= 0 && x < FB_WIDTH && y >= 0 && y < FB_HEIGHT;
}

/* Use the existing screen-entry routines for pages that allocate or bind
 * data. Only a destination is selected; no row action is executed. */
static bool jump_to(int target, int device) {
    if (target >= RA_DEST_SETTINGS && target <= RA_DEST_THEMES) {
        static const settings_subview_t pages[] = {
            SETTINGS_VIEW_CATEGORIES, SETTINGS_VIEW_ACTIVITIES, SETTINGS_VIEW_DISPLAY,
            SETTINGS_VIEW_TOUCH, SETTINGS_VIEW_POWER, SETTINGS_VIEW_SYSTEM,
            SETTINGS_VIEW_UPDATE, SETTINGS_VIEW_THEME_SCHEDULE
        };
        g_current_view = VIEW_SETTINGS;
        g_settings_subview = pages[target - RA_DEST_SETTINGS];
        g_selected_category = target == RA_DEST_SETTINGS ? 0 : target == RA_DEST_THEMES ? 1 : target - RA_DEST_PREFERENCES;
        g_selected_sub_item = 0;
        return true;
    }
    if (target == RA_DEST_THEME_SCHEDULE) {
        g_current_view = VIEW_SETTINGS;
        g_settings_subview = SETTINGS_VIEW_THEME_TIMES;
        g_selected_category = 1;
        g_selected_sub_item = 0;
        return true;
    }
    if (target >= RA_DEST_GRAPHIC_THEMES && target <= RA_DEST_NIGHT_THEME) {
        theme_pick_t pick;
        switch (target) {
            case RA_DEST_GRAPHIC_THEMES: pick = THEME_PICK_GRAPHIC; break;
            case RA_DEST_COLOUR_THEMES: pick = THEME_PICK_COLOUR; break;
            case RA_DEST_WALLPAPER: pick = THEME_PICK_WALLPAPER; break;
            case RA_DEST_DAY_THEME: pick = THEME_PICK_DAY; break;
            case RA_DEST_NIGHT_THEME: pick = THEME_PICK_NIGHT; break;
            default: return false;
        }
        settings_open_theme_picker(pick);
        if (g_settings_subview != SETTINGS_VIEW_THEME_PICKER || settings_theme_pick() != pick) return false;
        g_current_view = VIEW_SETTINGS;
        g_selected_category = 1;
        return true;
    }
    switch (target) {
        case RA_DEST_ACTIVITIES:
            ui_clear_activity_confirm();
            g_current_view = VIEW_ACTIVITIES;
            home_select_running();
            return true;
        case RA_DEST_DEVICES:
            open_device_browser();
            return true;
        case RA_DEST_DEVICE:
            if (device < 0 || device >= g_rf_device_count) return false;
            open_device_browser();
            g_browse_dev = device;
            g_browse_sel = 0;
            return true;
        case RA_DEST_ACTIVITY_COMMANDS: return ui_open_running_activity();
        case RA_DEST_NUMPAD: return numpad_open();
        case RA_DEST_FAVORITES: return favorites_open();
        case RA_DEST_GESTURES: return gestures_open();
        default: return false;
    }
}

static void jump(const remote_automation_request_t *r) {
    if (!touch_grabbed || !buttons_grabbed) { respond(false, "not_acquired"); return; }
    if (action.kind != ACTION_NONE || !ready() || !inputs_idle()) { respond(false, "not_ready"); return; }
    /* Modal confirmations and live pairing must be resolved normally. */
    if (g_menu_open || ui_help_active() || ui_sleep_active() || g_link_panel_open ||
        (g_key_hint_pending && is_remote_paired()) || ui_charging_page_active() || g_pairing_state == 1 ||
        g_factory_reset_stage || g_suspend_countdown_start_ms || g_unpair_confirm_active ||
        g_confirm_pending_idx >= 0 || g_confirm_pending_rf_code) {
        respond(false, "modal_active");
        return;
    }
    if (!jump_to(r->a, r->b)) { respond(false, "destination_unavailable"); return; }
    ui_view_t expected_view = g_current_view;
    settings_subview_t expected_page = g_settings_subview;
    int expected_device = g_browse_dev;
    /* Present the destination in one frame, without playing a page slide. */
    ui_press_cancel();
    pthread_mutex_lock(&g_render_mutex);
    transition_reset();
    pthread_mutex_unlock(&g_render_mutex);
    reset_idle_timer();
    render_screen();
    if (g_current_view != expected_view ||
        (expected_view == VIEW_SETTINGS && g_settings_subview != expected_page) ||
        (expected_view == VIEW_DEVICE_BROWSER && g_browse_dev != expected_device)) {
        respond(false, "destination_changed");
        return;
    }
    jump_target = r->a;
    printf("[*] UI automation: direct destination %d\n", jump_target);
    bool displayed = ready();
    respond(displayed, displayed ? "jumped" : "not_ready");
    jump_target = 0;
}

static void begin_action(const remote_automation_request_t *r) {
    if (!touch_grabbed || !buttons_grabbed) { respond(false, "not_acquired"); return; }
    if (action.kind != ACTION_NONE) { respond(false, "action_active"); return; }
    if (!ready() || !inputs_idle()) { respond(false, "not_ready"); return; }
    if (r->op == RA_BEGIN_TOUCH) {
        if (!g_touch_enabled || !coordinate(r->a, r->b) || !coordinate(r->c, r->d)) {
            respond(false, "touch_unavailable");
            return;
        }
        action.kind = ACTION_TOUCH;
        action.x1 = r->a; action.y1 = r->b;
        action.x2 = r->c; action.y2 = r->d;
    } else {
        if (!key_supported(r->a) || (capacitive_key(r->a) && !g_cap_buttons_enabled)) {
            respond(false, "key_unavailable");
            return;
        }
        if (!r->rf_allowed && !local_key(r->a)) {
            respond(false, "rf_permission_required");
            return;
        }
        action.kind = ACTION_KEY;
        action.key = r->a;
        action.rf_allowed = r->rf_allowed != 0;
    }
    reset_idle_timer();
    respond(true, "armed");
}

static void handle_request(const remote_automation_request_t *r, uint64_t now_ms) {
    if (r->version != REMOTE_AUTOMATION_VERSION) { respond(false, "protocol_version"); return; }
    lease_deadline = now_ms + REMOTE_AUTOMATION_LEASE_MS;
    if (action.finishing && r->op != RA_ABORT && r->op != RA_RELEASE) { close_client(); return; }
    switch (r->op) {
        case RA_ACQUIRE: acquire(); break;
        case RA_STATE: respond(true, "state"); break;
        case RA_JUMP: jump(r); break;
        case RA_BEGIN_TOUCH: case RA_BEGIN_KEY: begin_action(r); break;
        case RA_FINISH:
            if (action.kind == ACTION_NONE || r->a < 0 || r->a > REMOTE_AUTOMATION_MAX_MS) {
                respond(false, "invalid_finish");
                break;
            }
            action.expected_frames = (unsigned)r->a;
            action.finishing = true;
            action.finish_deadline = now_ms + 5000;
            break;
        case RA_RELEASE: case RA_ABORT:
            cancel_action();
            release_grabs();
            respond(!touch_grabbed && !buttons_grabbed, "released");
            close_client();
            break;
        default: respond(false, "unknown_command"); break;
    }
}

static void finish_action(uint64_t now_ms) {
    if (!action.finishing) return;
    bool complete = action.downs == 1 && action.ups == 1 &&
                    (action.kind == ACTION_KEY || action.frames == action.expected_frames);
    bool timeout = now_ms >= action.finish_deadline;
    if (action.mismatch || action.downs > 1 || action.ups > 1 ||
        (action.kind == ACTION_TOUCH && action.frames > action.expected_frames) || (timeout && !complete)) {
        respond(false, "input_mismatch");
        close_client();
    } else if (complete && (settled() || timeout)) {
        respond(true, "verified");
        clear_action();
    }
}

static bool configure_fd(int fd) {
    return fd >= 0 && fd < FD_SETSIZE && fcntl(fd, F_SETFL, O_NONBLOCK) == 0 &&
           fcntl(fd, F_SETFD, FD_CLOEXEC) == 0;
}

void remote_automation_init(void (*cancel)(bool touch, int key)) {
    cancel_input = cancel;
    if (g_touch_fd < 0 || g_btn_fd < 0) return;
    listener = socket(AF_UNIX, SOCK_SEQPACKET, 0);
    struct sockaddr_un addr = { .sun_family = AF_UNIX };
    memcpy(addr.sun_path + 1, REMOTE_AUTOMATION_SOCKET, sizeof(REMOTE_AUTOMATION_SOCKET) - 1);
    socklen_t len = offsetof(struct sockaddr_un, sun_path) + sizeof(REMOTE_AUTOMATION_SOCKET);
    if (!configure_fd(listener) || bind(listener, (struct sockaddr *)&addr, len) < 0 || listen(listener, 2) < 0) {
        perror("[-] UI automation socket");
        if (listener >= 0) close(listener);
        listener = -1;
    }
}

void remote_automation_select(fd_set *fds, int *max_fd, struct timeval *timeout) {
    if (listener >= 0) {
        FD_SET(listener, fds);
        if (listener > *max_fd) *max_fd = listener;
    }
    if (client >= 0) {
        FD_SET(client, fds);
        if (client > *max_fd) *max_fd = client;
    }
    if ((client >= 0 || touch_grabbed || buttons_grabbed) && (timeout->tv_sec > 0 || timeout->tv_usec > 100000)) {
        timeout->tv_sec = 0;
        timeout->tv_usec = 100000;
    }
}

void remote_automation_poll(const fd_set *fds, uint64_t now_ms) {
    if (client >= 0 && now_ms >= lease_deadline) close_client();
    if (client < 0 && (touch_grabbed || buttons_grabbed)) release_grabs();
    if (listener >= 0 && FD_ISSET(listener, fds)) {
        int fd = accept(listener, NULL, NULL);
        struct ucred cred;
        socklen_t len = sizeof(cred);
        if (fd >= 0) {
            if (!configure_fd(fd) || getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) < 0 ||
                cred.uid != 0 || client >= 0 || touch_grabbed || buttons_grabbed) {
                const char denied[] = "{\"ok\":false,\"status\":\"unavailable\"}";
                send(fd, denied, sizeof(denied) - 1, MSG_NOSIGNAL);
                close(fd);
            } else {
                client = fd;
                lease_deadline = now_ms + 5000;
                /* FD_ISSET has the old select snapshot. Read the newly accepted client next pass. */
                return;
            }
        }
    }
    if (client >= 0 && FD_ISSET(client, fds)) {
        remote_automation_request_t request;
        ssize_t n = recv(client, &request, sizeof(request), MSG_TRUNC);
        if (n == sizeof(request)) handle_request(&request, now_ms);
        else if (n >= 0 || (errno != EAGAIN && errno != EINTR)) close_client();
    }
    if (client >= 0) finish_action(now_ms);
}

void remote_automation_shutdown(void) {
    close_client();
    if (listener >= 0) close(listener);
    listener = -1;
}

void remote_automation_touch_down(int x, int y) {
    if (action.kind == ACTION_NONE) return;
    if (action.kind != ACTION_TOUCH) { action.mismatch = true; return; }
    action.downs++;
    action.frames++;
    action.down_x = x; action.down_y = y;
    if (x != action.x1 || y != action.y1) action.mismatch = true;
}

void remote_automation_touch_move(void) {
    if (action.kind == ACTION_TOUCH) action.frames++;
    else if (action.kind == ACTION_KEY) action.mismatch = true;
}

void remote_automation_touch_up(int x, int y, bool accepted) {
    if (action.kind == ACTION_NONE) return;
    if (action.kind != ACTION_TOUCH) { action.mismatch = true; return; }
    action.ups++;
    action.up_x = x; action.up_y = y;
    if (!accepted || x != action.x2 || y != action.y2) action.mismatch = true;
}

bool remote_automation_key(int code, int value, bool capacitive, bool accepted) {
    if (action.kind == ACTION_NONE) return true;
    if (action.kind != ACTION_KEY || code != action.key || capacitive != capacitive_key(action.key)) {
        action.mismatch = true;
        return true;
    }
    /* The view can change between arming and dispatch. Recheck conditional
     * local-only buttons on both edges before the normal RF path sees them. */
    if (!action.rf_allowed && !capacitive && !local_key(code)) {
        action.mismatch = true;
        return false;
    }
    if (value == 1) { action.downs++; if (!accepted) action.mismatch = true; }
    else if (value == 0) action.ups++;
    else if (value != 2) action.mismatch = true;
    return true;
}

void remote_automation_input_lost(void) {
    if (action.kind != ACTION_NONE) action.mismatch = true;
}
