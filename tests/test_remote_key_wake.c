/*
 * test_remote_key_wake.c - the remote's main loop (the real remote_main.c, its main() renamed)
 * on the mock hardware: hard keys arrive on the button pipe, touches on the touch pipe. What the
 * remote does is recorded in order: every write to the radio (the re-sync packet, each frame by
 * type), the unblank of the display (the panel powered up), every drawn frame and the backlight
 * lit. The unblank and the drawing are slowed down by 40 ms each, as a stand-in for the real
 * display, so the order is beyond doubt. The framebuffer blank ioctls are recorded too: by default
 * the panel is powered down at every blank and up at every wake, with Clean Wake on it is never
 * touched.
 *
 * The backlight is lit only after the first frame is shown (a powered-up panel is white until
 * then: the white flash at every wake), and fades up; the idle blank fades it down first.
 *
 * A hard key pressed while the screen is off must reach the Hub first:
 *   radio re-sync, key frame, and only then unblank and first frame.
 * The screen used to be lit first: unblank, two re-syncs, a full frame, then the key frame.
 *
 * Also checked: no second re-sync behind the key frame, a release that is already waiting goes
 * out before the unblank and one that comes during the unblank before the first frame, a touch
 * with the screen off only wakes, and a key with the screen on is sent as before. OK on Help's list
 * of single fixes sends one fix however long it is held, and none once the screen was off: the key
 * that lights it is for the activity. And on the
 * gesture screen, through the touch device: a swipe's key goes out while the finger moves, is held
 * while it stays, and is released when it lifts.
 *
 * A picture from the Hub in front: the menu, the page and the gesture pad behind it get no keys and no
 * touches, Back (the Elite's too) or a touch closes it, and the remote does not sleep.
 *
 * Run with the mock library and a fresh mock root:
 *   HARMONY_MOCK_DIR=<dir> HARMONY_MOCK_ROLE=remote LD_PRELOAD=libmock_hardware.so ./test_remote_key_wake
 * Linked with -Wl,--wrap=system,--wrap=open,--wrap=settimeofday (the helpers remote_ui starts on
 * the device and a few device nodes must never be touched on a host) and
 * -Wl,--wrap=write,--wrap=ioctl,--wrap=render_screen (the record).
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>

#include "wait_until.h"

/* The main loop's wait: the test sees when it stands there (settle()) */
static volatile unsigned s_waits;
static volatile bool s_waiting;
static int loop_select(int n, fd_set *r, fd_set *w, fd_set *e, struct timeval *tv) {
    __atomic_add_fetch(&s_waits, 1, __ATOMIC_SEQ_CST);
    __atomic_store_n(&s_waiting, true, __ATOMIC_SEQ_CST);
    int got = select(n, r, w, e, tv);
    __atomic_store_n(&s_waiting, false, __ATOMIC_SEQ_CST);
    return got;
}

#define main remote_ui_main
#define select loop_select
#include "../payload/source/remote/remote_main.c"
#undef select
#include "../payload/source/sha256.h"
#undef main

#define KEY_VOLUMEUP_CODE 115
#define RF_VOLUMEUP       0x00E9
#define UNBLANK_MS        40  /* a panel driver that does not wait for the panel to settle */
#define UNBLANK_618_MS    150 /* the 6.18 one does: sleep out + 120 ms, display on + 20 ms */
#define RENDER_MS         40

/* ---- the record ---- */
#define MAX_EVENTS 4096
static pthread_mutex_t s_ev_lock = PTHREAD_MUTEX_INITIALIZER;
static struct { char what[12]; uint64_t us; } s_ev[MAX_EVENTS];
static int s_ev_count;

static uint64_t now_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)ts.tv_nsec / 1000ULL;
}

static void note(const char *what) {
    pthread_mutex_lock(&s_ev_lock);
    if (s_ev_count < MAX_EVENTS) {
        snprintf(s_ev[s_ev_count].what, sizeof(s_ev[0].what), "%s", what);
        s_ev[s_ev_count].us = now_us();
        s_ev_count++;
    }
    pthread_mutex_unlock(&s_ev_lock);
}

static int mark(void) {
    pthread_mutex_lock(&s_ev_lock);
    int n = s_ev_count;
    pthread_mutex_unlock(&s_ev_lock);
    return n;
}

/* Index of the first `what` at or after `from`, -1 when there is none */
static int first(const char *what, int from) {
    int found = -1;
    pthread_mutex_lock(&s_ev_lock);
    for (int i = from; i < s_ev_count && found < 0; i++) {
        if (strcmp(s_ev[i].what, what) == 0) found = i;
    }
    pthread_mutex_unlock(&s_ev_lock);
    return found;
}

static int count(const char *what, int from) {
    int n = 0;
    pthread_mutex_lock(&s_ev_lock);
    for (int i = from; i < s_ev_count; i++) {
        if (strcmp(s_ev[i].what, what) == 0) n++;
    }
    pthread_mutex_unlock(&s_ev_lock);
    return n;
}

static void order(int from, char *out, size_t len) {
    out[0] = '\0';
    pthread_mutex_lock(&s_ev_lock);
    for (int i = from; i < s_ev_count; i++) {
        size_t used = strlen(out);
        if (used + 16 >= len) break;
        snprintf(out + used, len - used, "%s%s", i > from ? " > " : "", s_ev[i].what);
    }
    pthread_mutex_unlock(&s_ev_lock);
}

/* ---- wrapped calls ---- */
int __wrap_system(const char *cmd) { (void)cmd; return 0; }
int __wrap_settimeofday(const struct timeval *tv, const void *tz) { (void)tv; (void)tz; return 0; }

/* No thread can be started while this is set, as with no memory left */
static volatile bool s_no_threads = false;
static pthread_t s_repeat_tid;
static int s_repeat_tid_set;
static void *repeat_thread_wrap(void *arg) {
    s_repeat_tid = pthread_self();
    __atomic_store_n(&s_repeat_tid_set, 1, __ATOMIC_SEQ_CST);
    return key_repeat_thread(arg);
}
int __real_pthread_create(pthread_t *th, const pthread_attr_t *attr, void *(*fn)(void *), void *arg);
int __wrap_pthread_create(pthread_t *th, const pthread_attr_t *attr, void *(*fn)(void *), void *arg) {
    if (s_no_threads) return EAGAIN;
    return __real_pthread_create(th, attr, fn == key_repeat_thread ? repeat_thread_wrap : fn, arg);
}

/* The backlight's sysfs file while it is open (each write opens it), the writes and the last level */
static int s_backlight_fd = -1;
static volatile int s_bl_writes = 0;
static volatile int s_bl_last = -1;
static volatile int s_unblank_ms = UNBLANK_MS;

int __real_open(const char *path, int flags, ...);
int __wrap_open(const char *path, int flags, ...) {
    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = (mode_t)va_arg(ap, int);
        va_end(ap);
    }
    /* never the host's own nodes and files */
    if (path && (strcmp(path, "/dev/watchdog") == 0 ||
                 strcmp(path, "/dev/input/event3") == 0 || strcmp(path, "/etc/TZ") == 0 ||
                 strncmp(path, "/var/run/", 9) == 0)) {
        errno = ENOENT;
        return -1;
    }
    int fd = __real_open(path, flags, mode);
    if (path && strcmp(path, BACKLIGHT_SYSFS) == 0) s_backlight_fd = fd;
    else if (fd >= 0 && fd == s_backlight_fd) s_backlight_fd = -1; /* the number was reused */
    return fd;
}

/* The number of the newest request about Help's single fixes; the key presses sent */
static volatile uint8_t s_fix_nr;
static volatile int s_presses;
static uint8_t s_ack[25]; /* the payload of the last ACK */

static int s_clock_step; /* the held clock goes on by so many ms once the next press is out */
static void clock_step(void);

/* Every write to the radio: the re-sync packet (0x12 ...) or a frame (0x20, mode|slot, 0x12, ...) */
ssize_t __real_write(int fd, const void *buf, size_t n);
ssize_t __wrap_write(int fd, const void *buf, size_t n) {
    if (fd >= 0 && fd == s_backlight_fd && buf && n > 0) {
        /* the first step of a fade up (or a lit level) after a dark one */
        static bool s_lit = true;
        bool lit = ((const char *)buf)[0] != '0';
        int level_was = s_bl_last;
        s_bl_writes++;
        s_bl_last = atoi((const char *)buf);
        if (lit && !s_lit) note("light");
        else if (!lit && s_lit) note("blank");
        if (lit && s_bl_last > level_was && s_bl_last == g_brightness_val * 6) note("full");
        s_lit = lit;
    }
    if (fd >= 0 && fd == g_rf_fd && buf) {
        const uint8_t *b = (const uint8_t *)buf;
        if (n == 10 && b[0] == 0x12) note("resync");
        else if (n == 32 && b[0] == 0x20 && b[2] == 0x12) {
            if (b[5] == RF_MSG_BUTTON_PRESS) {
                uint16_t key = (uint16_t)((b[7] << 8) | b[8]);
                if (b[9] == 0x01) s_presses++;
                if (key == RF_KEY_SWIPE_UP) note(b[9] == 0x01 ? "swipe-press" : (b[9] == 0x02 ? "swipe-hold" : "swipe-rel"));
                else if (key != RF_VOLUMEUP) note("other-key");
                else note(b[9] == 0x01 ? "press" : (b[9] == 0x02 ? "hold" : "release"));
                if (b[9] == 0x01) clock_step();
            } else if (b[5] == RF_MSG_ACK) memcpy(s_ack, &b[7], sizeof(s_ack));
            else if (b[5] == RF_MSG_ACTIVITY_REQUEST) note("activity");
            else if (b[5] == RF_MSG_SYNC_REQUEST) note("sync");
            else if (b[5] == RF_MSG_FIX_REQUEST) {
                s_fix_nr = b[7 + 21];
                note(b[7] == RF_FIX_LIST ? "fix-list" : "fix");
            }
            else if (b[5] == RF_MSG_DEVICE_CMD_REQUEST) {
                uint8_t flags = b[7 + 23];
                note((flags & RF_CMD_FLAG_PRESS) ? "btn-press" : (flags & RF_CMD_FLAG_HOLD) ? "btn-hold" :
                     (flags & RF_CMD_FLAG_RELEASE) ? "btn-rel" : "btn-tap");
            }
            else note("frame");
        }
    }
    return __real_write(fd, buf, n);
}

/* Volume Up comes up as soon as the display is being unblanked */
static volatile bool s_release_in_unblank;
static void key_event(int32_t value);

int __real_ioctl(int fd, unsigned long request, void *arg);
/* The keys the test holds down for the kernel's key state (EVIOCGKEY), on the buttons and on the
 * touch device, 0 none: then the ioctl fails on the pipe as before */
static volatile int s_held_key = 0, s_held_touch = 0;

static bool same_device(int fd, int dev) {
    struct stat a, b;
    return fd >= 0 && dev >= 0 && fstat(fd, &a) == 0 && fstat(dev, &b) == 0 && a.st_ino == b.st_ino && a.st_dev == b.st_dev;
}

/* Whether both are one open of the device (dup()): they share the queue and the status flags */
static bool same_open(int a, int b) {
    int fa = fcntl(a, F_GETFL), fb = fcntl(b, F_GETFL);
    if (a < 0 || b < 0 || fa < 0 || fa != fb) return false;
    fcntl(b, F_SETFL, fb ^ O_APPEND);
    bool same = fcntl(a, F_GETFL) != fa;
    fcntl(b, F_SETFL, fb);
    return same;
}

static int open_fds(void) {
    int n = 0;
    DIR *d = opendir("/proc/self/fd");
    while (d && readdir(d)) n++;
    if (d) closedir(d);
    return n;
}
/* Exit and Menu down on the buttons */
static volatile bool s_held_exit_menu = false;

int __wrap_ioctl(int fd, unsigned long request, ...) {
    va_list ap;
    va_start(ap, request);
    void *arg = va_arg(ap, void *);
    va_end(ap);
    bool key_state = _IOC_TYPE(request) == 'E' && _IOC_NR(request) == 0x18;
    int held = !key_state ? 0 : same_device(fd, g_btn_fd) ? s_held_key : same_device(fd, g_touch_fd) ? s_held_touch : 0;
    if (key_state && (same_open(fd, g_btn_fd) || same_open(fd, g_touch_fd))) {
        /* the kernel drops the key events this open of the device has not read (evdev_handle_get_val()) */
        struct input_event unread;
        while (read(fd, &unread, sizeof(unread)) == (ssize_t)sizeof(unread)) {}
    }
    if (held > 0) {
        size_t len = _IOC_SIZE(request);
        memset(arg, 0, len);
        if ((size_t)held / 8 < len) ((unsigned char *)arg)[held / 8] |= (unsigned char)(1 << (held % 8));
        return 0;
    }
    if (key_state && same_device(fd, g_btn_fd) && s_held_exit_menu) {
        size_t len = _IOC_SIZE(request);
        memset(arg, 0, len);
        ((unsigned char *)arg)[174 / 8] |= (unsigned char)(1 << (174 % 8));
        ((unsigned char *)arg)[139 / 8] |= (unsigned char)(1 << (139 % 8));
        return 0;
    }
    if (request == FBIOBLANK) {
        bool on = (long)arg == FB_BLANK_UNBLANK;
        note(on ? "panel-on" : "panel-off");
        if (on) {
            note("unblank");
            if (s_release_in_unblank) {
                s_release_in_unblank = false;
                key_event(0);
            }
            usleep(s_unblank_ms * 1000);
        }
        /* the kernel's sysfs file shows the ioctl's blank state too */
        int bfd = __real_open(FB_BLANK_SYSFS, O_WRONLY);
        if (bfd >= 0) {
            if (__real_write(bfd, on ? "0\n" : "4\n", 2) < 0) perror("write blank state");
            close(bfd);
        }
    }
    return __real_ioctl(fd, request, arg);
}

/* The screen steps the navigation keys take (handle_navigation_key() codes) */
void __real_handle_navigation_key(int code, int value);
static int s_last_nav_step = -1; /* the code of the last navigation press */
void __wrap_handle_navigation_key(int code, int value) {
    if (value == 1) s_last_nav_step = code;
    if (value == 0) note("nav-release");
    else if (code == 78) note(value == 2 ? "nav-up-rep" : "nav-up");
    else if (code == 148) note("nav-select");
    else if (code == 158) note("nav-back");
    else note("nav-other");
    __real_handle_navigation_key(code, value);
}

/* What the overlays get from the main loop: the code each handler is given. Help is made active
 * by s_force_help (its question needs the Hub's answers) and takes the keys its handler takes */
static int s_ov_code = -1;
static bool s_force_help;
bool __real_ui_menu_handle_key(int code);
bool __wrap_ui_menu_handle_key(int code) { s_ov_code = code; return __real_ui_menu_handle_key(code); }
bool __real_ui_sleep_handle_key(int code);
bool __wrap_ui_sleep_handle_key(int code) { s_ov_code = code; return __real_ui_sleep_handle_key(code); }
bool __real_ui_help_active(void);
bool __wrap_ui_help_active(void) { return s_force_help || __real_ui_help_active(); }
bool __real_ui_help_handle_key(int code);
bool __wrap_ui_help_handle_key(int code) {
    s_ov_code = code;
    if (!s_force_help) return __real_ui_help_handle_key(code);
    switch (code) { /* a question on screen: ui_help_handle_key()'s keys */
        case 105: case 106: case 103: case 108: case 78: case 74:
        case 28: case 352: case 148: case 158: case 202: case 174: return true;
        default: return false;
    }
}

bool __real_ui_apps_handle_key(int code);
bool __wrap_ui_apps_handle_key(int code) { s_ov_code = code; return __real_ui_apps_handle_key(code); }
/* An app in front: the keys it takes are the ones the test sets, and it gets the key's own code */
static int s_app_takes = -1, s_app_code = -1;
static bool s_app_front;
bool __real_remote_plugin_app_foreground(void);
bool __wrap_remote_plugin_app_foreground(void) { return s_app_front || __real_remote_plugin_app_foreground(); }
bool __real_remote_plugin_app_key(int code, int value);
bool __wrap_remote_plugin_app_key(int code, int value) {
    if (value == 1) s_app_code = code;
    return code == s_app_takes || __real_remote_plugin_app_key(code, value);
}

/* The remote's clock, held where a check is about a key or a finger that goes up before a time is
 * over (the 300 ms to a hold frame, the 150 ms to a held button), however slow the machine is */
static volatile uint64_t s_clock_held;
uint64_t __real_get_monotonic_ms(void);
uint64_t __wrap_get_monotonic_ms(void) {
    uint64_t held = __atomic_load_n(&s_clock_held, __ATOMIC_SEQ_CST);
    return held ? held : __real_get_monotonic_ms();
}
static void clock_hold(void) { __atomic_store_n(&s_clock_held, __real_get_monotonic_ms(), __ATOMIC_SEQ_CST); }
static void clock_go(void) { __atomic_store_n(&s_clock_held, 0, __ATOMIC_SEQ_CST); }
static void clock_step(void) {
    int ms = __atomic_exchange_n(&s_clock_step, 0, __ATOMIC_SEQ_CST);
    if (ms) __atomic_add_fetch(&s_clock_held, ms, __ATOMIC_SEQ_CST);
}

/* key_repeat_thread()'s waits (first hold, 140 ms repeat, idle wait) do not pass while the clock is held */
int __real_usleep(useconds_t us);
int __wrap_usleep(useconds_t us) {
    int rc = __real_usleep(us);
    if (__atomic_load_n(&s_repeat_tid_set, __ATOMIC_SEQ_CST) && pthread_equal(pthread_self(), s_repeat_tid)) {
        while (__atomic_load_n(&s_clock_held, __ATOMIC_SEQ_CST)) __real_usleep(1000);
    } else {
        while (us >= 200000 && __atomic_load_n(&s_clock_held, __ATOMIC_SEQ_CST)) __real_usleep(1000);
    }
    return rc;
}

/* Drawing takes until the test clears this */
static volatile bool s_draw_on, s_drawing;
void __real_render_screen(void);
void __wrap_render_screen(void) {
    if (g_fb_mem && g_screen_on) { /* otherwise render_screen() returns without drawing */
        note("render");
        usleep(RENDER_MS * 1000);
        while (s_draw_on) {
            s_drawing = true;
            usleep(1000);
        }
        s_drawing = false;
    }
    __real_render_screen();
}

/* ---- the test ---- */
static int s_failures = 0;
#define CHECK(cond, ...) do { \
    if (cond) { printf("  [ok] "); printf(__VA_ARGS__); printf("\n"); } \
    else { printf("  [FAIL] "); printf(__VA_ARGS__); printf("\n"); s_failures++; } \
} while (0)

static int s_btn_w = -1;   /* writes to /dev/input/event0 */
static int s_touch_w = -1; /* writes to the touchscreen */

/* The main loop has read every event there is, has drawn, and waits for the next one */
static bool loop_idle(void) {
    unsigned at = __atomic_load_n(&s_waits, __ATOMIC_SEQ_CST);
    int keys = 0, touches = 0;
    return __atomic_load_n(&s_waiting, __ATOMIC_SEQ_CST) && !(g_screen_on && g_screen_dirty) &&
           ioctl(s_btn_w, FIONREAD, &keys) == 0 && keys == 0 && ioctl(s_touch_w, FIONREAD, &touches) == 0 && touches == 0 &&
           __atomic_load_n(&s_waiting, __ATOMIC_SEQ_CST) && at == __atomic_load_n(&s_waits, __ATOMIC_SEQ_CST);
}

/* At least ms, and until the main loop is through with everything it got: a slow machine gives a
 * check behind it the same picture */
static void settle(int ms) {
    __real_usleep((useconds_t)ms * 1000);
    if (!WAIT_UNTIL(loop_idle(), 10000)) printf("      the main loop is still busy after 10 s\n");
}

static void finger(bool down, int x, int y);
/* A finger down and up again, before the time that makes it a hold */
static void tap(int x, int y) {
    clock_hold();
    finger(true, x, y);
    settle(20);
    finger(false, 0, 0);
    settle(20);
    clock_go();
    settle(150);
}

static void *run_remote(void *arg) {
    (void)arg;
    char *argv[] = { "remote_ui", NULL };
    remote_ui_main(1, argv);
    return NULL;
}

static void fill_event(struct input_event *ev, uint16_t type, uint16_t code, int32_t value) {
    memset(ev, 0, sizeof(*ev));
    ev->type = type;
    ev->code = code;
    ev->value = value;
}

/* One key event and its EV_SYN, in one write */
static void key_event(int32_t value) {
    struct input_event ev[2];
    fill_event(&ev[0], EV_KEY, KEY_VOLUMEUP_CODE, value);
    fill_event(&ev[1], EV_SYN, 0, 0);
    if (__real_write(s_btn_w, ev, sizeof(ev)) != (ssize_t)sizeof(ev)) perror("write key event");
}

static void touch_event(uint16_t type, uint16_t code, int32_t value) {
    struct input_event ev;
    fill_event(&ev, type, code, value);
    if (__real_write(s_touch_w, &ev, sizeof(ev)) != (ssize_t)sizeof(ev)) perror("write touch event");
}

/* A finger down and up as the kernel's touch driver reports them: the whole packet in one write */
static void finger(bool down, int x, int y) {
    struct input_event ev[5];
    int n = 0;
    fill_event(&ev[n++], EV_KEY, 330, down);
    if (down) {
        fill_event(&ev[n++], EV_ABS, ABS_X, x);
        fill_event(&ev[n++], EV_ABS, ABS_Y, y);
    }
    fill_event(&ev[n++], EV_ABS, ABS_PRESSURE, down ? 40 : 0);
    fill_event(&ev[n++], EV_SYN, 0, 0);
    if (__real_write(s_touch_w, ev, n * sizeof(ev[0])) != (ssize_t)(n * sizeof(ev[0]))) perror("write finger");
}

/* The commands of a running activity with one full-width button under (BTN_X, BTN_Y) */
#define BTN_X 60
#define BTN_Y 60
static void open_button_page(void) {
    memset(&g_rf_buttons[0], 0, sizeof(g_rf_buttons[0]));
    snprintf(g_rf_buttons[0].context_id, sizeof(g_rf_buttons[0].context_id), "%s", "40001");
    snprintf(g_rf_buttons[0].label, sizeof(g_rf_buttons[0].label), "%s", "Mute");
    g_rf_buttons[0].context_type = RF_CTYPE_SCREEN_BTN;
    g_rf_buttons[0].action_type = 1;
    g_rf_button_count = 1;
    g_has_hub_config = true;
    g_charging_page_until_ms = 0;
    snprintf(g_active_activity_id, sizeof(g_active_activity_id), "%s", "40001");
    g_current_view = VIEW_DEVICES;
    g_screen_dirty = true;
    settle(250);
}

/* As it was at the start, for the cases that follow */
static void close_button_page(void) {
    g_rf_button_count = 0;
    g_has_hub_config = false;
    snprintf(g_active_activity_id, sizeof(g_active_activity_id), "%s", "-1");
    g_current_view = VIEW_ACTIVITIES;
    g_screen_dirty = true;
    settle(100);
}

static bool wait_for(const char *what, int from, int ms) {
    return WAIT_UNTIL(first(what, from) >= 0, ms);
}

static bool wait_screen(bool on, int ms) {
    return WAIT_UNTIL(g_screen_on == on, ms);
}

/* The screen goes off the way the idle timeout turns it off (the power thread calls this too).
 * The pause lets the main loop finish what it draws and the re-sync hold of the case before end. */
static int screen_off(void) {
    settle(250);
    fb_set_blank(true);
    settle(20);
    return mark();
}

/* A touch while the backlight fades down, lifted after the fade has stopped */
static void *touch_soon(void *arg) {
    (void)arg;
    int level = s_bl_last;
    (void)WAIT_UNTIL(s_bl_last < level, 10000);
    touch_event(EV_ABS, ABS_X, 400);
    touch_event(EV_ABS, ABS_Y, 500);
    touch_event(EV_KEY, 330, 1);
    touch_event(EV_SYN, 0, 0);
    settle(300);
    touch_event(EV_KEY, 330, 0);
    touch_event(EV_SYN, 0, 0);
    return NULL;
}

/* The power thread's wake after a suspend: it comes 100 ms after the key that ended it */
static void *wake_later(void *arg) {
    (void)arg;
    settle(100);
    reset_idle_timer();
    return NULL;
}

static bool blank_file_says_on(const char *md) {
    char path[512], buf[8] = "";
    snprintf(path, sizeof(path), "%s/sysfs/fb0_blank", md);
    FILE *f = fopen(path, "r");
    if (!f) return false;
    if (!fgets(buf, sizeof(buf), f)) buf[0] = '\0';
    fclose(f);
    return buf[0] == '0';
}

static void send_key(int code, int value) {
    struct input_event ev[2];
    fill_event(&ev[0], EV_KEY, (uint16_t)code, value);
    fill_event(&ev[1], EV_SYN, 0, 0);
    if (__real_write(s_btn_w, ev, sizeof(ev)) != (ssize_t)sizeof(ev)) perror("write");
    settle(150);
}

/* A picture from the Hub (48x32, red), as its blob; true when it is on the screen */
static bool picture_from_hub(void) {
    static const uint8_t mpeg[] = {
        0x00, 0x00, 0x01, 0xb3, 0x03, 0x00, 0x20, 0x13, 0xff, 0xff, 0xe0, 0x18, 0x00, 0x00, 0x01, 0xb8, 0x00,
        0x08, 0x00, 0x40, 0x00, 0x00, 0x01, 0x00, 0x00, 0x0f, 0xff, 0xf8, 0x00, 0x00, 0x01, 0x01, 0x13, 0xf2,
        0x14, 0xa5, 0x2f, 0x99, 0xbf, 0x70, 0xb9, 0x4a, 0x52, 0x22, 0xe5, 0x29, 0x48, 0x88, 0x00, 0x00, 0x01,
        0x02, 0x13, 0xf2, 0x14, 0xa5, 0x2f, 0x99, 0xbf, 0x70, 0xb9, 0x4a, 0x52, 0x22, 0xe5, 0x29, 0x48, 0x88
    };
    uint8_t p[21] = { RF_BLOB_KIND_PICTURE, RF_BLOB_FMT_RAW, sizeof(mpeg) }, d[2 + 2 * RF_LARGE_DATA_BYTES] = {0}, dg[32];
    uint32_t crc = rf_crc32(mpeg, sizeof(mpeg));
    memcpy(&p[6], &crc, 4);
    rf_frame_t f;
    rf_build_frame(&f, 1, RF_MSG_BLOB_START, 1, RF_FLAG_ACK_REQ, p, 10);
    /* the first 5 s after a close it is refused */
    for (int i = 0; i < 60; i++) {
        s_ack[1] = 0xEE;
        handle_hub_frame_remote(&f);
        if (s_ack[1] == RF_BLOB_OK) break;
        if (s_ack[1] != RF_BLOB_CLOSED) return false;
        usleep(5200000);
    }
    for (uint32_t i = 0; i * RF_LARGE_DATA_BYTES < sizeof(mpeg); i++) {
        size_t off = i * RF_LARGE_DATA_BYTES, n = sizeof(mpeg) - off;
        memset(d, 0, sizeof(d));
        d[0] = (uint8_t)(RF_OTA_HDR_DATA | i);
        memcpy(&d[2], &mpeg[off], n < RF_LARGE_DATA_BYTES ? n : RF_LARGE_DATA_BYTES);
        remote_blob_data(d, RF_LARGE_DATA_BYTES);
    }
    sha256_ctx_t c;
    sha256_init(&c);
    sha256_update(&c, mpeg, sizeof(mpeg));
    sha256_final(dg, &c);
    p[0] = 1;
    memcpy(&p[1], dg, 20);
    rf_build_frame(&f, 1, RF_MSG_BLOB_END, 2, RF_FLAG_ACK_REQ, p, 21);
    handle_hub_frame_remote(&f);
    (void)WAIT_UNTIL(remote_picture_active(), 10000);
    settle(100);
    return remote_picture_active();
}

int main(void) {
    printf("[*] test_remote_key_wake\n");
    const char *md = getenv("HARMONY_MOCK_DIR");
    if (!md || !md[0] || !getenv("LD_PRELOAD")) {
        printf("[-] run with HARMONY_MOCK_DIR=<fresh dir> HARMONY_MOCK_ROLE=remote LD_PRELOAD=libmock_hardware.so\n");
        return 1;
    }
    setenv("HARMONY_MOCK_ROLE", "remote", 1);
    char path[512];
    mkdir(md, 0777);
    snprintf(path, sizeof(path), "%s/sysfs", md);
    mkdir(path, 0777);

    /* the input devices: pipes this test writes events to */
    snprintf(path, sizeof(path), "%s/btn_pipe", md);
    unlink(path);
    if (mkfifo(path, 0666) != 0) { perror("mkfifo btn_pipe"); return 1; }
    s_btn_w = __real_open(path, O_RDWR | O_NONBLOCK);
    snprintf(path, sizeof(path), "%s/touch_pipe", md);
    unlink(path);
    if (mkfifo(path, 0666) != 0) { perror("mkfifo touch_pipe"); return 1; }
    s_touch_w = __real_open(path, O_RDWR | O_NONBLOCK);
    snprintf(path, sizeof(path), "%s/gyro_pipe", md);
    unlink(path);
    if (mkfifo(path, 0666) != 0) { perror("mkfifo gyro_pipe"); return 1; }
    int gyro_w = __real_open(path, O_RDWR | O_NONBLOCK);

    /* the radio: /dev/rfspi is this socket for a process in the remote role */
    struct sockaddr_un sun;
    memset(&sun, 0, sizeof(sun));
    sun.sun_family = AF_UNIX;
    snprintf(sun.sun_path, sizeof(sun.sun_path), "%s/remote_rf.sock", md);
    unlink(sun.sun_path);
    int srv = socket(AF_UNIX, SOCK_STREAM, 0);
    if (srv < 0 || bind(srv, (struct sockaddr *)&sun, sizeof(sun)) != 0 || listen(srv, 1) != 0) {
        perror("radio socket");
        return 1;
    }

    /* 0. No thread for the fades: the level is set at once, or a wake would stay dark. The wakes
     *    below fade, so the next request has started the thread. */
    printf("[-] the backlight without a thread for its fades\n");
    s_no_threads = true;
    set_backlight_level(0);
    backlight_fade_to(3, BL_FADE_IN_MS);
    CHECK(s_bl_last == 18 && backlight_current_raw() == 18, "a level is set at once (%d, want 18)", s_bl_last);
    backlight_fade_to(0, BL_FADE_OUT_MS);
    CHECK(s_bl_last == 0 && backlight_current_raw() == 0, "and so is dark (%d)", s_bl_last);
    s_no_threads = false;

    pthread_t th;
    pthread_create(&th, NULL, run_remote, NULL);
    int radio = accept(srv, NULL, NULL);
    if (radio < 0) { perror("accept"); return 1; }
    (void)WAIT_UNTIL(g_btn_fd >= 0 && g_rf_fd >= 0, 20000);
    CHECK(g_btn_fd >= 0 && g_rf_fd >= 0, "remote_ui runs on the mock (buttons and radio open)");
    if (g_btn_fd < 0 || g_rf_fd < 0) return 1;
    g_deep_standby_min = 0;       /* no suspend: this is about the screen */
    g_key_hint_pending = false;   /* the first-use hint takes a key by itself */
    CHECK(wait_screen(true, 10000), "the screen is on after the start");
    settle(300);
    g_charging_page_until_ms = 0; /* so does the charging page of a power source seen at the start */

    /* remote_ui takes the blobs that a Hub offers it: an icon after its ICON_START, a config push */
    printf("[-] the blob kinds\n");
    uint8_t ist[25] = { 0, 40, 0, 2, 0, 't', 'v' }, bst[10] = { RF_BLOB_KIND_ICON, RF_BLOB_FMT_RAW, 40 };
    rf_frame_t bf;
    rf_build_frame(&bf, 1, RF_MSG_ICON_START, 1, RF_FLAG_ACK_REQ, ist, sizeof(ist));
    handle_hub_frame_remote(&bf);
    CHECK(s_ack[1] == RF_ICON_STATUS_OK && s_ack[2] == RF_ICON_BY_BLOB, "an ICON_START asks for a blob");
    rf_build_frame(&bf, 1, RF_MSG_BLOB_START, 2, RF_FLAG_ACK_REQ, bst, sizeof(bst));
    handle_hub_frame_remote(&bf);
    CHECK(s_ack[1] == RF_BLOB_OK, "and takes it (status %u)", s_ack[1]);
    rf_build_frame(&bf, 1, RF_MSG_BLOB_END, 3, RF_FLAG_ACK_REQ, bst, sizeof(bst)); /* no data: closed */
    handle_hub_frame_remote(&bf);
    bst[0] = RF_BLOB_KIND_CONFIG;
    rf_build_frame(&bf, 1, RF_MSG_BLOB_START, 4, RF_FLAG_ACK_REQ, bst, sizeof(bst));
    handle_hub_frame_remote(&bf);
    CHECK(s_ack[1] == RF_BLOB_BUSY, "a config push without its clear: busy, the kind is known (status %u)", s_ack[1]);

    char seq[512];
    int m, press, unblank, render, resync, release;

    /* 1. A hard key with the screen off: radio, key, then the screen */
    printf("[-] a hard key pressed with the screen off\n");
    m = screen_off();
    CHECK(!g_screen_on, "the screen is off");
    clock_hold(); /* the wake asks for its re-sync 50 ms behind the key, in the 100 ms of its hold */
    s_clock_step = 50;
    key_event(1);
    wait_for("render", m, 10000);
    settle(20);
    order(m, seq, sizeof(seq));
    printf("      order: %s\n", seq);
    press = first("press", m);
    unblank = first("unblank", m);
    render = first("render", m);
    resync = first("resync", m);
    CHECK(count("press", m) == 1, "the press is sent, once (%d press frame(s))", count("press", m));
    CHECK(press >= 0 && unblank >= 0 && press < unblank, "the key frame goes out before the unblank of the display");
    CHECK(press >= 0 && render >= 0 && press < render, "and before the first frame is drawn");
    CHECK(resync >= 0 && press >= 0 && resync < press && s_ev[press].us - s_ev[resync].us >= 4500,
          "the radio is re-synced before the key frame, with the chip's 5 ms between them (%.1f ms)",
          (resync >= 0 && press > resync) ? (s_ev[press].us - s_ev[resync].us) / 1000.0 : -1.0);
    CHECK(press >= 0 && count("resync", press) == 0, "no second re-sync behind the key frame (%d)",
          press >= 0 ? count("resync", press) : -1);
    CHECK(g_screen_on && blank_file_says_on(md) && unblank >= 0 && render > unblank,
          "the screen is on afterwards and a frame was drawn");
    CHECK(g_suspend_hold_until_ms > get_monotonic_ms(), "no suspend can start right behind the key");
    int wake = m;
    m = mark();
    key_event(0);
    settle(20);
    clock_go();
    settle(150);
    CHECK(count("release", m) == 1 && count("press", m) == 0 && count("hold", press) == 0,
          "the release of the key that woke the screen: one release frame, no hold frame (%d, %d)",
          count("release", m), count("hold", press));
    wait_for("light", wake, 10000);
    int light = first("light", wake);
    CHECK(light >= 0 && render >= 0 && light > render && s_ev[light].us - s_ev[render].us >= 25000,
          "the backlight is lit only after the first frame is shown, not at the unblank (%.1f ms after it)",
          (light > render && render >= 0) ? (s_ev[light].us - s_ev[render].us) / 1000.0 : -1.0);
    CHECK(light >= 0 && unblank >= 0 && s_ev[light].us - s_ev[unblank].us >= 130000,
          "and not before the panel has settled when the driver did not wait for it (%.1f ms from the unblank)",
          (light >= 0 && unblank >= 0) ? (s_ev[light].us - s_ev[unblank].us) / 1000.0 : -1.0);
    (void)WAIT_UNTIL(s_bl_last == g_brightness_val * 6, 10000);
    settle(100);
    CHECK(s_bl_last == g_brightness_val * 6, "and it fades up to the set level (%d, want %d)", s_bl_last, g_brightness_val * 6);

    /* 1b. The 6.18 panel driver has waited when the unblank returns: no second wait, the light
     *     comes with the first frame, at the lowest level, and is full soon after */
    printf("[-] a wake with a panel driver that waits itself, brightness 2\n");
    int brightness_was = g_brightness_val;
    g_brightness_val = 2;
    s_unblank_ms = UNBLANK_618_MS;
    double lit_ms = 0, full_ms = 0;
    int full = -1, steps = 0;
    bool in_order = true;
    /* The times are the real ones: a machine that stood still gets another go */
    for (int go = 0; go < 6 && in_order && (go == 0 || full_ms >= 480 || steps < 5); go++) {
        m = screen_off();
        int writes_dark = s_bl_writes;
        reset_idle_timer(); /* as a pickup does; returns with the first frame drawn */
        wait_for("full", m, 10000);
        order(m, seq, sizeof(seq));
        printf("      order: %s\n", seq);
        unblank = first("unblank", m);
        render = first("render", m);
        light = first("light", m);
        full = first("full", m);
        steps = s_bl_writes - writes_dark;
        in_order = unblank >= 0 && render > unblank && light > render && full > light &&
                   s_ev[light].us - s_ev[render].us >= (RENDER_MS + 25) * 1000;
        if (!in_order) break;
        lit_ms = (s_ev[light].us - s_ev[unblank].us) / 1000.0;
        full_ms = (s_ev[full].us - s_ev[unblank].us) / 1000.0;
    }
    CHECK(in_order, "the first frame, 30 ms for it to be scanned out, then the light");
    /* 150 unblank + 10 radio + 40 frame + 30 scan out + 120 fade, and the thread's 10 ms steps */
    if (in_order) CHECK(full_ms < 480, "full level %.0f ms after the start of the unblank, first light after %.0f ms", full_ms, lit_ms);
    CHECK(steps >= 5, "in steps (%d)", steps);
    CHECK(count("resync", m) == 1, "the radio is re-synced once (%d)", count("resync", m));

    /* 1c. After a suspend two threads wake the screen, the main loop for the key and the power
     *     thread, the second one while the first is still in the unblank. One wake, either way round. */
    printf("[-] a second thread wakes the screen during the unblank\n");
    for (int key_first = 1; key_first >= 0; key_first--) {
        m = screen_off();
        pthread_t waker;
        if (key_first) key_event(1);
        pthread_create(&waker, NULL, wake_later, NULL);
        if (!key_first) {
            wait_for("unblank", m, 10000);
            key_event(1);
        }
        pthread_join(waker, NULL);
        wait_for("full", m, 10000);
        key_event(0);
        settle(150);
        order(m, seq, sizeof(seq));
        printf("      order: %s\n", seq);
        press = first("press", m);
        render = first("render", m);
        light = first("light", m);
        CHECK(count("unblank", m) == 1 && count("press", m) == 1 && count("release", m) == 1,
              "one unblank, one press, one release");
        CHECK(render >= 0 && light > render, "the light comes after the first frame (%s first)",
              key_first ? "the key" : "the other thread");
        CHECK(!key_first || count("resync", press) <= 1, "and the radio is re-synced once at most behind the key (%d)",
              count("resync", press));
        CHECK(g_screen_on, "the screen is on");
    }
    s_unblank_ms = UNBLANK_MS;
    g_brightness_val = brightness_was;

    /* 2. A quick tap, press and release both waiting when the remote reads them */
    printf("[-] a quick tap with the screen off, press and release read together\n");
    int later_wakes = mark(); /* the wakes after the first one, which powered the panel up */
    m = screen_off();
    {
        struct input_event ev[4];
        fill_event(&ev[0], EV_KEY, KEY_VOLUMEUP_CODE, 1);
        fill_event(&ev[1], EV_SYN, 0, 0);
        fill_event(&ev[2], EV_KEY, KEY_VOLUMEUP_CODE, 0);
        fill_event(&ev[3], EV_SYN, 0, 0);
        if (__real_write(s_btn_w, ev, sizeof(ev)) != (ssize_t)sizeof(ev)) perror("write tap");
    }
    wait_for("render", m, 10000);
    settle(120);
    order(m, seq, sizeof(seq));
    printf("      order: %s\n", seq);
    press = first("press", m);
    release = first("release", m);
    unblank = first("unblank", m);
    CHECK(press >= 0 && release > press && unblank > release && count("press", m) == 1 && count("release", m) == 1,
          "press and release both go out before the unblank");
    CHECK(count("hold", m) == 0 && g_screen_on, "no hold frame, and the screen is on");

    /* 3. The release comes while the display is being unblanked */
    printf("[-] the release arrives during the unblank\n");
    m = screen_off();
    s_release_in_unblank = true;
    clock_hold();
    key_event(1);
    wait_for("release", m, 10000);
    clock_go();
    wait_for("render", m, 10000);
    settle(120);
    order(m, seq, sizeof(seq));
    printf("      order: %s\n", seq);
    press = first("press", m);
    release = first("release", m);
    unblank = first("unblank", m);
    render = first("render", m);
    CHECK(press >= 0 && unblank > press && release > unblank && render > release,
          "press, unblank, release, and only then the first frame");
    CHECK(count("press", m) == 1 && count("release", m) == 1 && count("hold", m) == 0, "one press, one release, no hold");

    /* 4. A touch with the screen off only wakes */
    printf("[-] a touch with the screen off\n");
    m = screen_off();
    ui_view_t view_before = g_current_view;
    touch_event(EV_ABS, ABS_X, 400);
    touch_event(EV_ABS, ABS_Y, 500);
    touch_event(EV_KEY, 330, 1);
    touch_event(EV_SYN, 0, 0);
    touch_event(EV_KEY, 330, 0);
    touch_event(EV_SYN, 0, 0);
    wait_for("render", m, 10000);
    settle(120);
    order(m, seq, sizeof(seq));
    printf("      order: %s\n", seq);
    CHECK(g_screen_on && first("unblank", m) >= 0 && first("render", m) >= 0 && count("resync", m) >= 1,
          "a touch wakes the screen and the radio");
    CHECK(count("press", m) + count("hold", m) + count("release", m) + count("other-key", m) + count("activity", m) == 0 &&
          g_current_view == view_before, "and does nothing else (no key or activity frame, same view)");

    /* 5. A key with the screen on: as before */
    printf("[-] a hard key with the screen on\n");
    settle(250);
    m = mark();
    clock_hold();
    key_event(1);
    settle(100);
    key_event(0);
    settle(20);
    clock_go();
    settle(150);
    order(m, seq, sizeof(seq));
    printf("      order: %s\n", seq);
    press = first("press", m);
    release = first("release", m);
    CHECK(count("press", m) == 1 && count("release", m) == 1 && release > press && count("hold", m) == 0,
          "one press frame, then one release frame");
    CHECK(count("unblank", m) == 0 && count("resync", m) == 0, "no wake of the display or the radio");

    /* 5b. Another thread asks whether a key is down (as the one that sends an app's data does) while
     *     the release waits behind a frame being drawn: the question must not take the release away */
    printf("[-] the key state is asked while a release waits to be read\n");
    settle(250);
    m = mark();
    key_event(1);
    wait_for("hold", m, 10000);
    s_draw_on = true;
    CHECK(WAIT_UNTIL(s_drawing, 10000), "a frame is being drawn");
    key_event(0);
    remote_key_held();
    s_draw_on = false;
    settle(700);
    order(m, seq, sizeof(seq));
    printf("      order: %s\n", seq);
    release = first("release", m);
    CHECK(count("release", m) == 1 && count("hold", release < 0 ? m : release) == 0,
          "the release goes out and no hold frame comes after it (%d release frame(s))", count("release", m));
    CHECK(!remote_held_key_info(NULL, NULL, NULL), "and no key counts as held");
    if (remote_held_key_info(NULL, NULL, NULL)) key_event(0);
    s_held_key = KEY_VOLUMEUP_CODE;
    CHECK(remote_key_held() && remote_hard_key_down(KEY_VOLUMEUP_CODE) && !remote_hard_key_down(KEY_VOLUMEUP_CODE + 1),
          "a key that is down is still seen");
    s_held_key = 0;
    CHECK(g_touch_fd >= 0, "the touch device is open");
    s_held_touch = 364;
    CHECK(remote_key_held() && !remote_hard_key_down(364), "so is a capacitive key of the touch device, which is no hard key");
    s_held_touch = 330;
    CHECK(!remote_key_held(), "a finger on the screen is no key");
    s_held_touch = 0;
    int fds = open_fds();
    for (int i = 0; i < 50; i++) remote_key_held();
    CHECK(open_fds() <= fds + 5, "50 questions leave no descriptors open (%d before, %d after)", fds, open_fds());
    settle(100);
    s_draw_on = true;
    g_screen_dirty = true;
    CHECK(WAIT_UNTIL(s_drawing, 10000), "a frame is being drawn");
    touch_event(EV_SYN, 0, 0);
    int waiting = 0, left = 0;
    ioctl(g_touch_fd, FIONREAD, &waiting);
    remote_key_held();
    ioctl(g_touch_fd, FIONREAD, &left);
    s_draw_on = false;
    CHECK(waiting > 0 && left == waiting, "a touch event that waits is still there after the question (%d of %d bytes)", left, waiting);
    settle(250);

    /* 6. Clean Wake off (the default, the blanks and wakes above): every blank powers the panel
     *    down and every wake powers it up again */
    printf("[-] the panel's power with Clean Wake off\n");
    CHECK(!g_clean_wake, "Clean Wake is off by default");
    CHECK(count("panel-off", later_wakes) == 3 && count("panel-on", later_wakes) == 3,
          "each of the three blanks powers the panel down and each wake powers it up (%d, %d)",
          count("panel-off", later_wakes), count("panel-on", later_wakes));

    /* 7. Clean Wake on: only the backlight goes off, so the kernel does not initialise the
     *    panel again at the wake (it then shows white until it has settled) */
    printf("[-] a blank and a wake with Clean Wake on\n");
    g_clean_wake = true;
    m = screen_off();
    key_event(1);
    wait_for("render", m, 10000);
    settle(120);
    key_event(0);
    settle(150);
    order(m, seq, sizeof(seq));
    printf("      order: %s\n", seq);
    wait_for("light", m, 10000);
    CHECK(g_screen_on && first("render", m) >= 0 && first("light", m) > first("render", m),
          "the screen wakes, a frame is drawn and only then is the backlight lit");
    CHECK(count("panel-off", m) == 0 && count("panel-on", m) == 0,
          "the panel is neither powered down nor up (%d, %d)",
          count("panel-off", m), count("panel-on", m));
    g_clean_wake = false;

    /* 7b. The idle blank fades the backlight down, in steps, and then blanks; activity during the
     *     fade stops it and the screen stays on */
    printf("[-] the idle blank fades down\n");
    (void)WAIT_UNTIL(s_bl_last == g_brightness_val * 6, 10000);
    settle(100);
    int timeout_was = g_timeout_seconds;
    g_timeout_seconds = 0; /* the fades below are this test's: the power thread's idle blank stays out */
    g_last_activity_time = time(NULL) - 1000; /* idle long ago, as at the timeout */
    int writes_before = s_bl_writes;
    uint64_t t_fade = now_us();
    bool blanked = fb_fade_out_and_blank();
    uint64_t fade_ms = (now_us() - t_fade) / 1000;
    CHECK(blanked && !g_screen_on && s_bl_last == 0, "the screen is off and dark afterwards (%d, %d, %d)", blanked, g_screen_on, s_bl_last);
    CHECK(fade_ms >= BL_FADE_OUT_MS - 50 && s_bl_writes - writes_before >= 5,
          "after a fade of %llu ms in %d steps", (unsigned long long)fade_ms, s_bl_writes - writes_before);
    m = mark();
    reset_idle_timer(); /* wakes, as a touch does */
    wait_for("light", m, 10000);
    (void)WAIT_UNTIL(s_bl_last == g_brightness_val * 6, 10000);
    settle(100);
    g_last_activity_time = time(NULL) - 1000;
    /* on the gesture screen, where any tap is a key (Tap) */
    g_charging_page_until_ms = 0;
    snprintf(g_active_activity_id, sizeof(g_active_activity_id), "%s", "40001");
    CHECK(gestures_open(), "the gesture screen is open for the touch below");
    ui_view_t view_fade = g_current_view;
    m = mark();
    {
        pthread_t toucher;
        pthread_create(&toucher, NULL, touch_soon, NULL);
        blanked = fb_fade_out_and_blank();
        pthread_join(toucher, NULL);
    }
    (void)WAIT_UNTIL(s_bl_last == g_brightness_val * 6, 10000);
    settle(100);
    CHECK(!blanked && g_screen_on && s_bl_last == g_brightness_val * 6,
          "a touch during the fade stops it: the screen stays on and comes back to its level (%d)", s_bl_last);
    CHECK(count("press", m) + count("release", m) + count("other-key", m) + count("activity", m) == 0 &&
          g_current_view == view_fade, "and the touch does nothing else, also at its lift (no Tap or other frame, same view)");
    g_timeout_seconds = timeout_was;

    /* 7c. A touch on the dark screen, on a button of the running activity: the rest of the driver's
     *     packet, a finger that stays and the lift send nothing, and the next touch acts again */
    printf("[-] a touch on a button with the screen off\n");
#define BTN_FRAMES(from) (count("btn-tap", from) + count("btn-press", from) + count("btn-hold", from) + count("btn-rel", from))
    ui_view_t view_was = g_current_view;
    char act_was[sizeof(g_active_activity_id)];
    snprintf(act_was, sizeof(act_was), "%s", g_active_activity_id);
    open_button_page();
    m = mark();
    tap(BTN_X, BTN_Y);
    CHECK(count("btn-tap", m) == 1, "with the screen on a tap sends the button (%d)", count("btn-tap", m));
    CHECK(first("btn-tap", m) >= 0 && first("render", m) > first("btn-tap", m),
          "a quick tap sends before the first frame");
    for (int stay = 0; stay < 2; stay++) {
        m = screen_off();
        finger(true, BTN_X, BTN_Y);
        wait_screen(true, 10000);
        usleep(stay ? 600000 : 20000); /* past the 150 ms that make a press a hold */
        finger(false, 0, 0);
        settle(300);
        order(m, seq, sizeof(seq));
        printf("      order: %s\n", seq);
        CHECK(g_screen_on && BTN_FRAMES(m) == 0, "the touch that wakes the screen sends no button%s (%d)",
              stay ? ", also when the finger stays" : "", BTN_FRAMES(m));
        m = mark();
        tap(BTN_X, BTN_Y);
        CHECK(count("btn-tap", m) == 1, "and the next tap sends it (%d)", count("btn-tap", m));
    }
    /* a button held when the screen goes off, then the finger moves: the wake releases it */
    m = mark();
    finger(true, BTN_X, BTN_Y);
    wait_for("btn-press", m, 10000);
    screen_off();
    int moved = mark();
    finger(true, BTN_X + 3, BTN_Y);
    wait_screen(true, 10000);
    settle(100);
    CHECK(count("btn-rel", moved) == 1, "a button held when the screen went off is released by the wake (%d)",
          count("btn-rel", moved));
    int released = mark();
    settle(400);
    finger(false, 0, 0);
    settle(200);
    CHECK(BTN_FRAMES(released) == 0 && !screen_btn_held(), "and the rest of that touch sends nothing (%d)", BTN_FRAMES(released));
    m = mark();
    tap(BTN_X, BTN_Y);
    CHECK(count("btn-tap", m) == 1, "the next tap sends the button again (%d)", count("btn-tap", m));
    close_button_page();
    g_current_view = view_was;
    snprintf(g_active_activity_id, sizeof(g_active_activity_id), "%s", act_was);

    /* 7b. Motion right after the blank is the remote being put down; later it is picked up */
    printf("[-] motion after the blank\n");
    g_suspended_ms += 5000; /* the time a suspend took is in both times */
    for (int late = 0; late < 2; late++) {
        struct input_event mv[2];
        fill_event(&mv[0], EV_ABS, ABS_X, 100 + late);
        fill_event(&mv[1], EV_SYN, 0, 0);
        bool ok = false;
        for (int go = 0; go < 6 && !ok; go++) {
            reset_idle_timer();
            settle(250);
            uint64_t blank_before = get_boot_ms();
            fb_set_blank(true);
            uint64_t blank_after = get_boot_ms();
            settle(20);
            snprintf(g_battery_info.powersource, sizeof(g_battery_info.powersource), "battery");
            if (late) {
                while (ms_since(get_boot_ms(), blank_after) < REMOTE_MOTION_SETTLE_MS + 50) usleep(10000);
            }
            if (__real_write(gyro_w, mv, sizeof(mv)) != (ssize_t)sizeof(mv)) perror("write motion");
            if (late) {
                ok = wait_screen(true, 10000);
            } else {
                settle(20);
                ok = !g_screen_on;
                if (!ok && ms_since(get_boot_ms(), blank_before) >= REMOTE_MOTION_SETTLE_MS) continue;
                break;
            }
        }
        CHECK(ok, "motion %s the screen", late ? "2 s after the blank lights" : "at the blank does not light");
    }

    /* 8. The gesture screen, through the touch device and the real main loop: a swipe up goes out
     *    while the finger is still on the screen, hold frames follow while it stays, and the
     *    release when it lifts */
    printf("[-] a swipe held on the gesture screen\n");
    settle(250);
    g_charging_page_until_ms = 0;
    snprintf(g_active_activity_id, sizeof(g_active_activity_id), "%s", "40001");
    CHECK(gestures_open(), "the gesture screen opens while an activity runs");
    m = mark();
    touch_event(EV_ABS, ABS_X, 120);
    touch_event(EV_ABS, ABS_Y, 240);
    touch_event(EV_KEY, 330, 1);
    touch_event(EV_SYN, 0, 0);
    for (int y = 230; y >= 140; y -= 10) {
        touch_event(EV_ABS, ABS_Y, y);
        touch_event(EV_SYN, 0, 0);
        settle(10);
    }
    wait_for("swipe-hold", m, 10000); /* the finger stays: hold frames */
    int swipe_press = first("swipe-press", m);
    int swipe_rel_early = first("swipe-rel", m);
    int lift = mark();
    touch_event(EV_KEY, 330, 0);
    touch_event(EV_SYN, 0, 0);
    settle(200);
    order(m, seq, sizeof(seq));
    printf("      order: %s\n", seq);
    CHECK(swipe_press >= 0 && swipe_rel_early < 0, "SwipeUp goes down while the finger is still on the screen");
    CHECK(count("swipe-hold", m) >= 1 && first("swipe-hold", m) < lift, "hold frames follow while the finger stays (%d)",
          count("swipe-hold", m));
    CHECK(first("swipe-rel", lift) >= 0 && count("swipe-press", m) == 1 && count("swipe-rel", m) == 1,
          "one press, and the release when the finger lifts");
    CHECK(g_current_view == VIEW_GESTURES && count("other-key", m) == 0, "the screen stays up, no other key");

    /* 8b. A finger resting on a screen that covers the running activity's buttons: no button under it
     *      is sent. A tap there never was. */
    printf("[-] a finger on a screen that covers the buttons\n");
    settle(250);
    ui_view_t view_covered = g_current_view;
    char act_covered[sizeof(g_active_activity_id)];
    snprintf(act_covered, sizeof(act_covered), "%s", g_active_activity_id);
    open_button_page();
    for (int cover = 0; cover < 5; cover++) {
        static const char *const names[] = { "no", "the switch", "the sync", "the update", "a plugin app's" };
        uint64_t since = get_monotonic_ms();
        if (cover == 1) {
            g_switching_total_ms = 20000;
            g_switching_start_ms = since;
        }
        g_sync_last_packet_ms = g_ota_last_packet_ms = since;
        g_is_switching_activity = cover == 1;
        g_is_syncing_config = cover == 2;
        g_is_ota_updating = cover == 3;
        s_app_front = cover == 4;
        settle(100);
        m = mark();
        finger(true, BTN_X, BTN_Y);
        if (cover == 0) wait_for("btn-press", m, 10000);
        settle(400); /* 150 ms make a press a hold */
        bool still = cover == 1 ? g_is_switching_activity : cover == 2 ? g_is_syncing_config :
                     cover == 3 ? g_is_ota_updating : true;
        s_app_front = false;
        g_is_switching_activity = g_is_syncing_config = g_is_ota_updating = false;
        int presses = count("btn-press", m);
        CHECK(still && presses == (cover == 0), "under %s screen: %d press(es) of the button", names[cover], presses);
        finger(false, 0, 0);
        settle(200);
    }

    /* The screen comes up while the finger is already down: before the press goes out, or later.
     * Nothing goes out under it, and the lift is no tap on the button when it has gone again. */
    for (int held = 0; held < 2; held++) {
        m = mark();
        if (!held) clock_hold(); /* the press does not go out before the switch screen is there */
        finger(true, BTN_X, BTN_Y);
        if (held) wait_for("btn-press", m, 10000);
        else settle(50);
        g_switching_total_ms = 20000;
        g_switching_start_ms = get_monotonic_ms();
        g_is_switching_activity = true;
        clock_go();
        if (held) wait_for("btn-rel", m, 10000);
        int up = mark();
        usleep(KEY_HOLD_INTERVAL_MS * 1000 + 300000);
        CHECK(g_is_switching_activity && count("btn-press", m) == held && count("btn-rel", m) == held &&
              count("btn-hold", up) == 0, "the switch screen %s: %d press(es), %d release(s), %d hold(s) under it",
              held ? "over a held button" : "before the press", count("btn-press", m), count("btn-rel", m),
              count("btn-hold", up));
        g_is_switching_activity = false;
        settle(100);
        up = mark();
        finger(false, 0, 0);
        settle(200);
        CHECK(count("btn-tap", up) + count("btn-press", up) + count("btn-rel", up) == 0, "and its lift sends nothing");
    }

    /* 8c. A screen button still held: as a held swipe (9), it keeps the screen on and the remote
     *      awake, for a minute at most, and a lift with the screen off releases it */
    printf("[-] a screen button held when the screen goes off\n");
    m = mark();
    finger(true, BTN_X, BTN_Y);
    wait_for("btn-press", m, 10000);
    CHECK(remote_suspend_blocked(), "the held button blocks the idle blank and the suspend");
    screen_off(); /* blanked anyway (past the limit, or by another path) */
    lift = mark();
    finger(false, 0, 0);
    wait_for("btn-rel", lift, 10000);
    CHECK(!g_screen_on && count("btn-rel", lift) == 1, "the lift with the screen off releases the button (%d)",
          count("btn-rel", lift));
    int btn_holds = count("btn-hold", lift);
    usleep(KEY_HOLD_INTERVAL_MS * 1000 * 2);
    CHECK(count("btn-hold", lift) == btn_holds && !remote_suspend_blocked(),
          "after it no hold frame, and the remote may sleep");
    reset_idle_timer();
    wait_screen(true, 10000);
    uint64_t long_ago = get_monotonic_ms();
    long_ago = long_ago > 61000 ? long_ago - 61000 : 0;
    screen_btn_touch_down(BTN_X, BTN_Y, long_ago);
    screen_btn_touch_tick(long_ago + 200);
    CHECK(screen_btn_held() && (long_ago == 0 || !remote_suspend_blocked()),
          "a button held for more than a minute no longer keeps the remote awake");
    screen_btn_touch_up();
    settle(200);
    close_button_page();
    g_current_view = view_covered;
    snprintf(g_active_activity_id, sizeof(g_active_activity_id), "%s", act_covered);

    /* 9. A swipe still held: it keeps the screen on and the remote awake as a held hard key does,
     *    and if the screen goes off under the finger anyway, the lift still releases the key
     *    (#355 review) */
    printf("[-] a swipe held when the screen goes off\n");
    settle(250);
    m = mark();
    touch_event(EV_ABS, ABS_X, 120);
    touch_event(EV_ABS, ABS_Y, 240);
    touch_event(EV_KEY, 330, 1);
    touch_event(EV_SYN, 0, 0);
    for (int y = 230; y >= 140; y -= 10) {
        touch_event(EV_ABS, ABS_Y, y);
        touch_event(EV_SYN, 0, 0);
        settle(10);
    }
    wait_for("swipe-press", m, 10000);
    CHECK(gestures_key_held() && remote_suspend_blocked(), "the held swipe blocks the idle blank and the suspend");
    screen_off(); /* blanked anyway (past the limit, or by another path) */
    CHECK(!g_screen_on, "the screen is off with the finger still down");
    lift = mark();
    touch_event(EV_KEY, 330, 0);
    touch_event(EV_SYN, 0, 0);
    wait_for("swipe-rel", lift, 10000);
    order(m, seq, sizeof(seq));
    printf("      order: %s\n", seq);
    CHECK(first("swipe-rel", lift) >= 0 && !gestures_key_held() && g_held_rf_code == 0,
          "the lift with the screen off releases the key");
    int holds_at_lift = count("swipe-hold", lift);
    usleep(KEY_HOLD_INTERVAL_MS * 1000 * 2);
    CHECK(count("swipe-hold", lift) == holds_at_lift, "no hold frame after the lift");

    /* The touch that wakes the screen only wakes it: on the pad it is not a Tap */
    m = mark();
    touch_event(EV_ABS, ABS_X, 120);
    touch_event(EV_ABS, ABS_Y, 240);
    touch_event(EV_KEY, 330, 1);
    touch_event(EV_SYN, 0, 0);
    wait_screen(true, 10000);
    settle(50);
    touch_event(EV_ABS, ABS_PRESSURE, 40);
    touch_event(EV_SYN, 0, 0);
    settle(50);
    touch_event(EV_KEY, 330, 0);
    touch_event(EV_SYN, 0, 0);
    settle(200);
    CHECK(g_screen_on && count("other-key", m) == 0 && g_current_view == VIEW_GESTURES,
          "the screen wakes, no Tap goes out");
    m = mark();
    tap(120, 240);
    CHECK(count("other-key", m) == 2, "the next tap is a Tap again (press and release: %d frames)", count("other-key", m));

    /* 10. A finger that was already down when the screen went off wakes it by moving, with no new
     *     down: its lift uses the waking up, and the next tap is a Tap (#355 second review) */
    printf("[-] a finger at rest when the screen goes off, then moved\n");
    settle(250);
    touch_event(EV_ABS, ABS_X, 120);
    touch_event(EV_ABS, ABS_Y, 240);
    touch_event(EV_KEY, 330, 1);
    touch_event(EV_SYN, 0, 0);
    settle(50);
    screen_off();
    CHECK(!g_screen_on, "the screen is off with the finger at rest");
    touch_event(EV_ABS, ABS_X, 124);
    touch_event(EV_SYN, 0, 0);
    wait_screen(true, 10000);
    settle(50);
    touch_event(EV_KEY, 330, 0);
    touch_event(EV_SYN, 0, 0);
    settle(200);
    CHECK(g_screen_on, "the move woke the screen");
    m = mark();
    tap(120, 240);
    CHECK(count("other-key", m) == 2, "the next tap is a Tap (press and release: %d frames)", count("other-key", m));

    /* 10b. The same with a swipe still held: the wake releases its key */
    printf("[-] a swipe held when the screen goes off, then moved\n");
    m = mark();
    finger(true, 120, 240);
    settle(20);
    for (int y = 230; y >= 140; y -= 10) {
        touch_event(EV_ABS, ABS_Y, y);
        touch_event(EV_SYN, 0, 0);
        settle(10);
    }
    wait_for("swipe-press", m, 10000);
    screen_off();
    int woken = mark();
    touch_event(EV_ABS, ABS_Y, 130);
    touch_event(EV_SYN, 0, 0);
    wait_screen(true, 10000);
    wait_for("swipe-rel", woken, 10000);
    settle(20); /* the main loop clears the held key after the frame is out */
    CHECK(count("swipe-rel", woken) == 1 && !gestures_key_held() && g_held_rf_code == 0, "the wake releases the key");
    settle(100);
    finger(false, 0, 0);
    settle(200);
    CHECK(count("swipe-rel", woken) == 1 && count("swipe-press", woken) == 0 && count("other-key", woken) == 0,
          "and the lift sends nothing more");
    m = mark();
    tap(120, 240);
    CHECK(count("other-key", m) == 2, "the next tap is a Tap (press and release: %d frames)", count("other-key", m));

    /* 7. Navigation keys, per activity: the D-pad Up as the Up key of every context (the running
     *    activity's, or the no-activity keys) steps the screen at once, again after
     *    KEY_HOLD_INTERVAL_MS while the kernel says it is down, then every NAV_HOLD_REPEAT_MS, and
     *    stops at its release; nothing goes to the Hub. OK as Select steps once, with no repeat. */
    printf("[-] a held navigation key\n");
    settle(300);
    uint16_t up_rf = linux_to_harmony_rf_key(103), ok_rf = linux_to_harmony_rf_key(28);
    g_nav_keys_per_activity = true;
    g_off_nav_keys[RF_NAV_ROLE_UP] = up_rf;
    g_off_nav_keys[RF_NAV_ROLE_SELECT] = ok_rf;
    /* the running activity (the gesture screen's) as the Hub config has it, with its keys */
    memset(&g_rf_activities[0], 0, sizeof(g_rf_activities[0]));
    memcpy(g_rf_activities[0].id, g_active_activity_id, sizeof(g_rf_activities[0].id) - 1);
    g_rf_activities[0].nav_keys[RF_NAV_ROLE_UP] = up_rf;
    g_rf_activities[0].nav_keys[RF_NAV_ROLE_SELECT] = ok_rf;
    g_rf_activity_count = 1;
    CHECK(nav_role_of_key(up_rf) == RF_NAV_ROLE_UP, "the D-pad Up is the running activity's Up key");
    m = mark();
    clock_hold();
    uint64_t held_ms_start = get_monotonic_ms();
    s_held_key = 103;
    {
        struct input_event ev[2];
        fill_event(&ev[0], EV_KEY, 103, 1);
        fill_event(&ev[1], EV_SYN, 0, 0);
        if (__real_write(s_btn_w, ev, sizeof(ev)) != (ssize_t)sizeof(ev)) perror("write");
    }
    settle(150);
    CHECK(count("nav-up", m) == 1 && count("nav-up-rep", m) == 0, "the press steps up once (%d, %d repeats)",
          count("nav-up", m), count("nav-up-rep", m));
    clock_go(); /* on by all the time it stood */
    usleep(KEY_HOLD_INTERVAL_MS * 1000 + 2 * NAV_HOLD_REPEAT_MS * 1000 + 60000); /* the first repeat, then two more */
    (void)WAIT_UNTIL(count("nav-up-rep", m) >= 2, 10000);
    int reps = count("nav-up-rep", m);
    uint64_t held_ms = get_monotonic_ms() - held_ms_start;
    CHECK(reps >= 2 && reps <= 1 + (int)((held_ms - KEY_HOLD_INTERVAL_MS) / NAV_HOLD_REPEAT_MS), "held, it repeats every %d ms after %d ms (%d repeats)", NAV_HOLD_REPEAT_MS,
          KEY_HOLD_INTERVAL_MS, reps);
    s_held_key = 0;
    {
        struct input_event ev[2];
        fill_event(&ev[0], EV_KEY, 103, 0);
        fill_event(&ev[1], EV_SYN, 0, 0);
        if (__real_write(s_btn_w, ev, sizeof(ev)) != (ssize_t)sizeof(ev)) perror("write");
    }
    settle(100);
    reps = count("nav-up-rep", m);
    usleep(4 * NAV_HOLD_REPEAT_MS * 1000);
    CHECK(count("nav-up-rep", m) == reps, "the release stops the repeats");
    CHECK(count("other-key", m) == 0 && count("press", m) == 0, "the navigation key never goes to the Hub");
    m = mark();
    {
        struct input_event ev[4];
        fill_event(&ev[0], EV_KEY, 28, 1);
        fill_event(&ev[1], EV_SYN, 0, 0);
        fill_event(&ev[2], EV_KEY, 28, 0);
        fill_event(&ev[3], EV_SYN, 0, 0);
        if (__real_write(s_btn_w, ev, sizeof(ev)) != (ssize_t)sizeof(ev)) perror("write");
    }
    settle(200);
    CHECK(count("nav-select", m) == 1 && count("other-key", m) == 0, "OK as Select selects once and is not sent");

    /* 8. Each role takes its own step (nav_role_step()): the old Physical Button Nav codes */
    {
        static const struct { int linux_code; int role; int step; const char *name; } roles[] = {
            { 103, RF_NAV_ROLE_UP, 78, "Up" },       { 108, RF_NAV_ROLE_DOWN, 74, "Down" },
            { 105, RF_NAV_ROLE_LEFT, 149, "Left" },  { 106, RF_NAV_ROLE_RIGHT, 203, "Right" },
            { 28, RF_NAV_ROLE_SELECT, 148, "Select" }, { 158, RF_NAV_ROLE_BACK, 158, "Back" },
        };
        for (size_t i = 0; i < sizeof(roles) / sizeof(roles[0]); i++) {
            g_rf_activities[0].nav_keys[roles[i].role] = linux_to_harmony_rf_key(roles[i].linux_code);
        }
        for (size_t i = 0; i < sizeof(roles) / sizeof(roles[0]); i++) {
            s_last_nav_step = -1;
            struct input_event ev[4];
            fill_event(&ev[0], EV_KEY, roles[i].linux_code, 1);
            fill_event(&ev[1], EV_SYN, 0, 0);
            fill_event(&ev[2], EV_KEY, roles[i].linux_code, 0);
            fill_event(&ev[3], EV_SYN, 0, 0);
            if (__real_write(s_btn_w, ev, sizeof(ev)) != (ssize_t)sizeof(ev)) perror("write");
            settle(150);
            CHECK(s_last_nav_step == roles[i].step, "the %s key takes the %s step (code %d, got %d)", roles[i].name,
                  roles[i].name, roles[i].step, s_last_nav_step);
        }
        memset(g_rf_activities[0].nav_keys, 0, sizeof(g_rf_activities[0].nav_keys));
        g_rf_activities[0].nav_keys[RF_NAV_ROLE_UP] = up_rf;
        g_rf_activities[0].nav_keys[RF_NAV_ROLE_SELECT] = ok_rf;
    }

    /* 9. With the menu open, a key with a role is that role's step for the menu: Play as Select
     *    is OK there, and does not run the Select step on the page behind */
    {
        g_rf_activities[0].nav_keys[RF_NAV_ROLE_SELECT] = linux_to_harmony_rf_key(207);
        ui_menu_open();
        m = mark();
        s_last_nav_step = -1;
        struct input_event ev[4];
        fill_event(&ev[0], EV_KEY, 207, 1);
        fill_event(&ev[1], EV_SYN, 0, 0);
        fill_event(&ev[2], EV_KEY, 207, 0);
        fill_event(&ev[3], EV_SYN, 0, 0);
        if (__real_write(s_btn_w, ev, sizeof(ev)) != (ssize_t)sizeof(ev)) perror("write");
        settle(200);
        CHECK(count("nav-select", m) == 0 && count("other-key", m) == 0,
              "with the menu open, Play as Select goes to the menu, not to the page behind or the Hub");
        if (g_menu_open) ui_menu_close();
        g_rf_activities[0].nav_keys[RF_NAV_ROLE_SELECT] = ok_rf;
    }
    /* 10. Each role with each overlay open (menu, Help, Sleep Timer), the D-pad, OK and Back as
     *     the six keys: the overlay gets the role's code (Left and Right as the D-pad's, which
     *     move between columns), nothing steps the page behind, nothing goes to the Hub */
    {
        static const struct { int linux_code; int role; int ov; const char *name; } roles[] = {
            { 103, RF_NAV_ROLE_UP, 78, "Up" },        { 108, RF_NAV_ROLE_DOWN, 74, "Down" },
            { 105, RF_NAV_ROLE_LEFT, 105, "Left" },   { 106, RF_NAV_ROLE_RIGHT, 106, "Right" },
            { 28, RF_NAV_ROLE_SELECT, 148, "Select" }, { 158, RF_NAV_ROLE_BACK, 158, "Back" },
        };
        static const char *const ovs[] = { "menu", "Help", "Sleep Timer", "Apps picker" };
        for (size_t i = 0; i < sizeof(roles) / sizeof(roles[0]); i++)
            g_rf_activities[0].nav_keys[roles[i].role] = linux_to_harmony_rf_key(roles[i].linux_code);
        ui_view_t view = g_current_view;
        for (int o = 0; o < 4; o++) {
            for (size_t i = 0; i < sizeof(roles) / sizeof(roles[0]); i++) {
                if (o == 0) ui_menu_open();
                else if (o == 1) s_force_help = true;
                else if (o == 2) ui_sleep_open();
                else ui_apps_open();
                bool open = o == 0 ? g_menu_open : o == 1 ? true : o == 2 ? ui_sleep_active() : ui_apps_active();
                m = mark();
                s_last_nav_step = -1;
                s_ov_code = -1;
                struct input_event ev[4];
                fill_event(&ev[0], EV_KEY, roles[i].linux_code, 1);
                fill_event(&ev[1], EV_SYN, 0, 0);
                fill_event(&ev[2], EV_KEY, roles[i].linux_code, 0);
                fill_event(&ev[3], EV_SYN, 0, 0);
                if (__real_write(s_btn_w, ev, sizeof(ev)) != (ssize_t)sizeof(ev)) perror("write");
                settle(150);
                CHECK(open && s_ov_code == roles[i].ov && s_last_nav_step == -1 && count("other-key", m) == 0 &&
                          count("press", m) == 0,
                      "%s open: the %s key gives it code %d (got %d), no page step (got %d), nothing to the Hub",
                      ovs[o], roles[i].name, roles[i].ov, s_ov_code, s_last_nav_step);
                s_force_help = false;
                if (g_menu_open) ui_menu_close();
                ui_sleep_close();
                ui_apps_close();
                g_current_view = view;
            }
        }
        /* an app in front: a key it takes is its own, with the key's own code, role or not */
        for (size_t i = 0; i < sizeof(roles) / sizeof(roles[0]); i++) {
            s_app_takes = roles[i].linux_code;
            s_app_code = -1;
            s_last_nav_step = -1;
            m = mark();
            struct input_event ev[4];
            fill_event(&ev[0], EV_KEY, roles[i].linux_code, 1);
            fill_event(&ev[1], EV_SYN, 0, 0);
            fill_event(&ev[2], EV_KEY, roles[i].linux_code, 0);
            fill_event(&ev[3], EV_SYN, 0, 0);
            if (__real_write(s_btn_w, ev, sizeof(ev)) != (ssize_t)sizeof(ev)) perror("write");
            settle(150);
            CHECK(s_app_code == roles[i].linux_code && s_last_nav_step == -1 && count("press", m) == 0,
                  "app in front: the %s key is the app's, code %d (got %d), no page step (got %d)", roles[i].name,
                  roles[i].linux_code, s_app_code, s_last_nav_step);
        }
        s_app_takes = -1;
        /* an app in front that does not take the key: a navigation role goes to the Hub as the
         * key it is (docs/REMOTE_PLUGINS.md), no page step, the app stays; the Back role leaves */
        s_app_front = true;
        for (size_t i = 0; i < sizeof(roles) / sizeof(roles[0]); i++) {
            s_last_nav_step = -1;
            m = mark();
            struct input_event ev[4];
            fill_event(&ev[0], EV_KEY, roles[i].linux_code, 1);
            fill_event(&ev[1], EV_SYN, 0, 0);
            fill_event(&ev[2], EV_KEY, roles[i].linux_code, 0);
            fill_event(&ev[3], EV_SYN, 0, 0);
            if (__real_write(s_btn_w, ev, sizeof(ev)) != (ssize_t)sizeof(ev)) perror("write");
            settle(150);
            if (roles[i].role == RF_NAV_ROLE_BACK)
                CHECK(s_last_nav_step == 158 && count("other-key", m) == 0,
                      "app in front, Back key not taken: the Back role leaves (step %d)", s_last_nav_step);
            else
                CHECK(s_last_nav_step == -1 && count("other-key", m) >= 1,
                      "app in front, %s key not taken: goes to the Hub (%d frames), no page step (got %d)", roles[i].name,
                      count("other-key", m), s_last_nav_step);
        }
        s_app_front = false;
        /* a key without a role still acts with the menu open: Volume Up goes to the Hub */
        ui_menu_open();
        m = mark();
        {
            struct input_event ev[4];
            fill_event(&ev[0], EV_KEY, KEY_VOLUMEUP_CODE, 1);
            fill_event(&ev[1], EV_SYN, 0, 0);
            fill_event(&ev[2], EV_KEY, KEY_VOLUMEUP_CODE, 0);
            fill_event(&ev[3], EV_SYN, 0, 0);
            if (__real_write(s_btn_w, ev, sizeof(ev)) != (ssize_t)sizeof(ev)) perror("write");
        }
        settle(200);
        CHECK(count("press", m) == 1, "with the menu open, Volume Up (no role) still goes to the Hub");
        if (g_menu_open) ui_menu_close();
        g_current_view = view;
        memset(g_rf_activities[0].nav_keys, 0, sizeof(g_rf_activities[0].nav_keys));
        g_rf_activities[0].nav_keys[RF_NAV_ROLE_UP] = up_rf;
        g_rf_activities[0].nav_keys[RF_NAV_ROLE_SELECT] = ok_rf;
    }
    /* 9. A device-page entry waiting for its confirm: the activity's Select key (here the D-pad
     *    Left) confirms it, as OK does, and does not also select; OK given another role does that role */
    {
        int view = g_current_view, dev = g_browse_dev, ndev = g_rf_device_count;
        if (g_rf_device_count < 1) g_rf_device_count = 1; /* a device page to be on */
        memset(g_rf_activities[0].nav_keys, 0, sizeof(g_rf_activities[0].nav_keys));
        g_rf_activities[0].nav_keys[RF_NAV_ROLE_SELECT] = linux_to_harmony_rf_key(105);
        g_rf_activities[0].nav_keys[RF_NAV_ROLE_UP] = ok_rf;
        g_current_view = VIEW_DEVICE_BROWSER;
        g_browse_dev = 0;
        for (int k = 0; k < 2; k++) {
            int code = k == 0 ? 105 : 28;
            g_confirm_pending_btn_ctype = 0xFE;
            g_confirm_pending_btn_idx = 0;
            g_confirm_pending_btn_deadline_ms = get_monotonic_ms() + 4000;
            m = mark();
            struct input_event ev[4];
            fill_event(&ev[0], EV_KEY, code, 1);
            fill_event(&ev[1], EV_SYN, 0, 0);
            fill_event(&ev[2], EV_KEY, code, 0);
            fill_event(&ev[3], EV_SYN, 0, 0);
            if (__real_write(s_btn_w, ev, sizeof(ev)) != (ssize_t)sizeof(ev)) perror("write");
            settle(200);
            if (k == 0)
                CHECK(count("nav-select", m) == 0 && count("nav-other", m) == 0 && count("other-key", m) == 0,
                      "device page: the Select key (Left) confirms the waiting entry, no select, nothing sent (%d, %d)",
                      count("nav-select", m), count("nav-other", m));
            else
                CHECK(count("nav-up", m) == 1, "device page: OK with the Up role steps up instead (%d)", count("nav-up", m));
        }
        g_confirm_pending_btn_ctype = 0;
        g_confirm_pending_btn_idx = -1;
        g_current_view = view;
        g_browse_dev = dev;
        g_rf_device_count = ndev;
    }
    g_nav_keys_per_activity = false;

    /* 11. Help's list of single fixes: OK held, and OK after the screen was off */
    printf("[-] OK on the list of single fixes\n");
    {
        memset(g_rf_activities[0].nav_keys, 0, sizeof(g_rf_activities[0].nav_keys));
        snprintf(g_active_activity_id, sizeof(g_active_activity_id), "%s", g_rf_activities[0].id);
        m = mark();
        ui_help_start();
        CHECK(first("fix-list", m) >= 0 && ui_help_active(), "Help asks for the list");
        rf_frame_t f;
        memset(&f, 0, sizeof(f));
        f.msg_type = RF_MSG_FIX_STATUS;
        const uint8_t entry[] = { RF_FIXST_ENTRY, s_fix_nr, 0, 1, 0, '7' };
        memcpy(f.payload, entry, sizeof(entry));
        ui_help_on_fix_status(&f);
        struct input_event ev[2];
        fill_event(&ev[1], EV_SYN, 0, 0);
        int presses = s_presses;
        static const struct { int code, value; } keys[] = { { 108, 1 }, { 108, 0 }, { 28, 1 }, { 28, 2 }, { 28, 2 }, { 28, 0 } };
        for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
            fill_event(&ev[0], EV_KEY, (uint16_t)keys[i].code, keys[i].value);
            if (__real_write(s_btn_w, ev, sizeof(ev)) != (ssize_t)sizeof(ev)) perror("write");
            settle(120);
            memset(f.payload, 0, sizeof(f.payload));
            f.payload[0] = RF_FIXST_SENT; /* its result: the row can be picked again */
            f.payload[1] = s_fix_nr;
            ui_help_on_fix_status(&f);
        }
        CHECK(count("fix", m) == 1 && s_presses == presses, "OK held through the result: one fix (%d), no key to the Hub (%d)",
              count("fix", m), s_presses - presses);
        CHECK(ui_help_active(), "the list stays, its row selected");
        m = screen_off();
        for (int v = 1; v >= 0; v--) {
            fill_event(&ev[0], EV_KEY, 28, v);
            if (__real_write(s_btn_w, ev, sizeof(ev)) != (ssize_t)sizeof(ev)) perror("write");
            settle(200);
        }
        CHECK(count("fix", m) == 0 && s_presses == presses + 1 && !ui_help_active(),
              "the screen was off: OK goes to the activity, no fix (%d fixes, %d presses)", count("fix", m), s_presses - presses);
    }

    printf("[-] Exit + Menu on a paired remote\n");
    ui_help_close();
    settle(300);
    if (!g_screen_on) { key_event(1); key_event(0); wait_screen(true, 10000); settle(300); }
    {
        int view = g_current_view, pairing = g_pairing_state;
        g_pairing_state = 2;
        g_current_view = VIEW_ACTIVITIES;
        g_nav_keys_per_activity = true;
        memset(g_rf_activities[0].nav_keys, 0, sizeof(g_rf_activities[0].nav_keys));
        s_held_exit_menu = true;
        send_key(174, 1);
        send_key(139, 1);
        settle(700);
        clock_hold(); /* no hold frame between the two releases */
        settle(20);
        m = mark();
        send_key(139, 0);
        send_key(174, 0);
        settle(200);
        int rel = count("other-key", m);
        clock_go();
        m = mark();
        settle(600);
        CHECK(rel == 2 && count("other-key", m) == 0 && g_current_view == VIEW_ACTIVITIES,
              "a short hold: both releases go to the Hub (%d), no holds after (%d)", rel, count("other-key", m));

        /* The rescue, with Exit as the Up key of the activity: from then on both keys do nothing */
        g_rf_activities[0].nav_keys[RF_NAV_ROLE_UP] = linux_to_harmony_rf_key(174);
        send_key(174, 1);
        send_key(139, 1);
        (void)WAIT_UNTIL(g_current_view == VIEW_SETTINGS, 30000);
        CHECK(g_current_view == VIEW_SETTINGS, "the hold opens Settings");
        settle(200);
        m = mark();
        settle(600);
        send_key(139, 0);
        send_key(174, 0);
        CHECK(count("other-key", m) == 0 && count("nav-up-rep", m) + count("nav-up", m) + count("nav-release", m) == 0,
              "after the rescue the held keys neither move the selection nor reach the Hub");
        s_held_exit_menu = false;
        memset(g_rf_activities[0].nav_keys, 0, sizeof(g_rf_activities[0].nav_keys));
        g_nav_keys_per_activity = false;
        g_pairing_state = pairing;
        g_current_view = view;
    }

    printf("[-] a picture from the Hub in front\n");
    ui_help_close();
    settle(300);
    if (!g_screen_on) { key_event(1); key_event(0); wait_screen(true, 10000); settle(300); }
    g_current_view = VIEW_ACTIVITIES;
    ui_menu_open();
    CHECK(picture_from_hub(), "it is shown");
    CHECK(remote_suspend_blocked(), "the remote does not sleep");
    m = mark();
    s_ov_code = -1;
    clock_hold(); /* no hold frames, however slow the machine is */
    send_key(108, 1);
    send_key(108, 0);
    send_key(28, 1);
    send_key(28, 0);
    clock_go();
    CHECK(s_ov_code == -1 && g_menu_open && count("other-key", m) == 4 && count("nav-other", m) + count("nav-select", m) == 0,
          "Down and OK go to the Hub, not to the menu behind it (%d frames)", count("other-key", m));
    g_charging_page_until_ms = get_monotonic_ms() + 60000;
    m = mark();
    send_key(412, 1);
    CHECK(!remote_picture_active() && g_charging_page_until_ms && g_menu_open, "the Elite's Back closes it, and only it");
    send_key(412, 0);
    CHECK(count("other-key", m) == 0, "that Back is not sent");
    g_charging_page_until_ms = 0;
    ui_menu_close();

    open_button_page();
    CHECK(picture_from_hub(), "shown over a page with a button");
    m = mark();
    finger(true, BTN_X, BTN_Y);
    settle(600);
    finger(false, 0, 0);
    settle(200);
    CHECK(count("btn-press", m) + count("btn-hold", m) + count("btn-tap", m) + count("btn-rel", m) == 0 &&
          !remote_picture_active(), "a touch closes it, the button behind it sends nothing");
    close_button_page();

    g_current_view = VIEW_GESTURES;
    CHECK(picture_from_hub(), "shown over the gesture screen");
    m = mark();
    finger(true, 120, 240);
    settle(20);
    for (int y = 230; y >= 140; y -= 10) {
        touch_event(EV_ABS, ABS_Y, y);
        touch_event(EV_SYN, 0, 0);
        settle(10);
    }
    settle(300);
    finger(false, 0, 0);
    settle(300);
    CHECK(count("swipe-press", m) + count("swipe-hold", m) + count("swipe-rel", m) + count("other-key", m) == 0 &&
          !remote_picture_active() && !gestures_key_held(), "a swipe closes it and sends no key");
    CHECK(!remote_suspend_blocked(), "and the remote may sleep again");
    g_current_view = VIEW_ACTIVITIES;

    g_running = false;
    {
        struct input_event ev;
        fill_event(&ev, EV_SYN, 0, 0); /* ends the main loop's wait */
        if (__real_write(s_btn_w, &ev, sizeof(ev)) != (ssize_t)sizeof(ev)) perror("write");
    }
    pthread_join(th, NULL);
    close(radio);

    if (s_failures) {
        printf("[-] test_remote_key_wake: %d check(s) failed\n", s_failures);
        return 1;
    }
    printf("[+] test_remote_key_wake passed\n");
    return 0;
}
