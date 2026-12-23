/* Harmony Elite 950 automation writer. remote_ui owns the evdev grabs and
 * verifies completed input using its local automation socket. No kernel memory
 * access or persistent device changes are performed by this utility. */
#define _GNU_SOURCE
#include "remote_automation_protocol.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <poll.h>
#include <signal.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define WIDTH 240
#define HEIGHT 320
#define FRAME_MS 12
#define MAX_SEGMENTS 24
#define MAX_ARGS (3 + MAX_SEGMENTS * 3)

static int control = -1, touch = -1, buttons = -1;
static volatile sig_atomic_t interrupted;
static struct input_absinfo ax, ay;
static int scale, raw_x, raw_y, x, y;
static unsigned frames;

static void on_signal(int signal_number) {
    (void)signal_number;
    interrupted = 1;
}

static uint64_t monotonic_ms(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) < 0) return 0;
    return (uint64_t)ts.tv_sec * 1000 + (unsigned)ts.tv_nsec / 1000000;
}

static int sleep_until(uint64_t deadline) {
    while (!interrupted) {
        uint64_t now = monotonic_ms();
        if (now >= deadline) return 0;
        uint64_t left = deadline - now;
        struct timespec ts = { (time_t)(left / 1000), (long)(left % 1000) * 1000000L };
        if (nanosleep(&ts, NULL) < 0 && errno != EINTR) return -1;
    }
    return -1;
}

static int sleep_ms(int ms) { return sleep_until(monotonic_ms() + (unsigned)ms); }

static int connect_ui(void) {
    control = socket(AF_UNIX, SOCK_SEQPACKET, 0);
    if (control < 0) return -1;
    struct sockaddr_un address = {.sun_family = AF_UNIX};
    memcpy(address.sun_path + 1, REMOTE_AUTOMATION_SOCKET, sizeof(REMOTE_AUTOMATION_SOCKET) - 1);
    socklen_t len = offsetof(struct sockaddr_un, sun_path) + sizeof(REMOTE_AUTOMATION_SOCKET);
    if (fcntl(control, F_SETFD, FD_CLOEXEC) < 0 || connect(control, (struct sockaddr *)&address, len) < 0) {
        perror("ui_inject: connect to remote_ui automation socket");
        close(control);
        control = -1;
        return -1;
    }
    return 0;
}

static int request(unsigned op, int a, int b, int c, int d, int rf, char *reply) {
    remote_automation_request_t r = { REMOTE_AUTOMATION_VERSION, op, a, b, c, d, rf };
    if (interrupted || control < 0) return -1;
    if (send(control, &r, sizeof(r), MSG_NOSIGNAL) != sizeof(r)) {
        perror("ui_inject: automation request");
        return -1;
    }
    uint64_t deadline = monotonic_ms() + 8000;
    struct pollfd p = { .fd = control, .events = POLLIN };
    int rc;
    do {
        uint64_t now = monotonic_ms();
        if (interrupted || now >= deadline) return -1;
        rc = poll(&p, 1, (int)(deadline - now));
    } while (rc < 0 && errno == EINTR);
    if (rc <= 0) {
        fprintf(stderr, "ui_inject: UI acknowledgement timed out\n");
        return -1;
    }
    ssize_t n = recv(control, reply, REMOTE_AUTOMATION_REPLY_MAX - 1, MSG_TRUNC);
    if (n <= 0 || n >= REMOTE_AUTOMATION_REPLY_MAX) {
        fprintf(stderr, "ui_inject: missing or oversized UI acknowledgement\n");
        return -1;
    }
    reply[n] = 0;
    if (strncmp(reply, "{\"ok\":true,", sizeof("{\"ok\":true,") - 1)) {
        fprintf(stderr, "ui_inject: %s\n", reply);
        return -1;
    }
    return 0;
}

static int simple_request(unsigned op, char *reply) {
    return request(op, 0, 0, 0, 0, 0, reply);
}

static int wait_ready(void) {
    char reply[REMOTE_AUTOMATION_REPLY_MAX];
    uint64_t deadline = monotonic_ms() + 8000;
    do {
        if (simple_request(RA_STATE, reply) < 0) return -1;
        if (strstr(reply, "\"ready\":true") && strstr(reply, "\"grabbed\":true")) return 0;
        if (sleep_ms(100) < 0) return -1;
    } while (monotonic_ms() < deadline);
    fprintf(stderr, "ui_inject: UI not ready: %s\n", reply);
    return -1;
}

static int acquire(void) {
    char reply[REMOTE_AUTOMATION_REPLY_MAX];
    if (connect_ui() < 0 || simple_request(RA_ACQUIRE, reply) < 0) return -1;
    return wait_ready();
}

static int find_device(const char *expected) {
    for (int i = 0; i < 16; i++) {
        char path[40], name[96] = {0};
        snprintf(path, sizeof(path), "/dev/input/event%d", i);
        int fd = open(path, O_RDWR | O_CLOEXEC);
        if (fd < 0) continue;
        if (ioctl(fd, EVIOCGNAME(sizeof(name)), name) >= 0 && strstr(name, expected)) return fd;
        close(fd);
    }
    fprintf(stderr, "ui_inject: missing device %s\n", expected);
    return -1;
}

static int touch_init(void) {
    if (touch < 0) touch = find_device("Clearpad");
    if (touch < 0 || ioctl(touch, EVIOCGABS(ABS_X), &ax) < 0 || ioctl(touch, EVIOCGABS(ABS_Y), &ay) < 0)
        return -1;
    if (ax.minimum != 0 || ay.minimum != 0 || ax.maximum < WIDTH - 1 || ay.maximum < HEIGHT - 1 ||
        ax.maximum > 65535 || ay.maximum > 65535 || ax.fuzz < 0 || ay.fuzz < 0 ||
        ax.fuzz > ax.maximum / 8 || ay.fuzz > ay.maximum / 8) {
        fprintf(stderr, "ui_inject: unsupported touch coordinate range\n");
        return -1;
    }
    scale = ax.maximum >= 2 * WIDTH && ay.maximum >= 2 * HEIGHT;
    raw_x = ax.value;
    raw_y = ay.value;
    return 0;
}

typedef struct { struct input_event events[12]; unsigned n; } batch_t;

static void add(batch_t *b, unsigned type, unsigned code, int value) {
    b->events[b->n++] = (struct input_event){.type = type, .code = code, .value = value};
}

static int send_batch(int fd, batch_t *b) {
    add(b, EV_SYN, SYN_REPORT, 0);
    size_t len = b->n * sizeof(b->events[0]);
    ssize_t n = write(fd, b->events, len);
    if (n != (ssize_t)len) {
        fprintf(stderr, "ui_inject: short/failed evdev write (%zd/%zu)\n", n, len);
        return -1;
    }
    return 0;
}

static int to_raw(int pixel, int size, const struct input_absinfo *a) {
    return scale ? (int)(((2L * pixel + 1) * (a->maximum + 1)) / (2L * size)) : pixel;
}

/* Force both axes on the first report, even when the kernel already holds
 * those values. An excursion outside the fuzz window followed by the exact
 * coordinate is consumed together at the final SYN_REPORT. */
static void coordinate(batch_t *b, unsigned code, int value, int *last,
                       const struct input_absinfo *a, int force) {
    if (!force && value == *last) return;
    int distance = abs(value - *last);
    if (distance == 0 || distance < 2 * a->fuzz) {
        int jump = a->fuzz ? 4 * a->fuzz : 1;
        int far = value + jump <= a->maximum ? value + jump : value - jump;
        add(b, EV_ABS, code, far);
    }
    add(b, EV_ABS, code, value);
    *last = value;
}

static void position(batch_t *b, int nx, int ny, int force) {
    coordinate(b, ABS_X, to_raw(nx, WIDTH, &ax), &raw_x, &ax, force);
    coordinate(b, ABS_Y, to_raw(ny, HEIGHT, &ay), &raw_y, &ay, force == 2);
    x = nx; y = ny;
}

static int down(int nx, int ny) {
    batch_t b = {0};
    add(&b, EV_KEY, BTN_TOUCH, 1);
    position(&b, nx, ny, 2);
    add(&b, EV_ABS, ABS_PRESSURE, 80);
    add(&b, EV_ABS, ABS_TOOL_WIDTH, 4);
    if (send_batch(touch, &b) < 0) return -1;
    frames = 1;
    return 0;
}

static int move_frame(int nx, int ny, int force) {
    batch_t b = {0};
    position(&b, nx, ny, force);
    if (!b.n) return 0;
    if (send_batch(touch, &b) < 0) return -1;
    frames++;
    return 0;
}

static int move_to(int nx, int ny, int ms) {
    if (ms <= 0) return move_frame(nx, ny, 0);
    int from_x = x, from_y = y;
    int steps = (ms + FRAME_MS - 1) / FRAME_MS;
    uint64_t start = monotonic_ms();
    for (int i = 1; i <= steps; i++) {
        if (sleep_until(start + (uint64_t)i * ms / steps) < 0) return -1;
        uint64_t elapsed = monotonic_ms() - start;
        int latest = elapsed >= (uint64_t)ms ? steps : (int)(elapsed * steps / ms);
        if (latest > i) i = latest; /* skip missed samples instead of bursting overdue reports */
        int dx = nx - from_x, dy = ny - from_y;
        int xi = from_x + (dx * i + (dx >= 0 ? steps / 2 : -steps / 2)) / steps;
        int yi = from_y + (dy * i + (dy >= 0 ? steps / 2 : -steps / 2)) / steps;
        if (move_frame(xi, yi, 0) < 0) return -1;
    }
    return 0;
}

/* The scroller measures its final 60 ms of reports. Deliver unchanged
 * positions explicitly so a drag's stationary tail really stops its velocity. */
static int still_for(int ms) {
    uint64_t end = monotonic_ms() + (unsigned)ms;
    while (monotonic_ms() < end) {
        uint64_t next = monotonic_ms() + 20;
        if (sleep_until(next < end ? next : end) < 0 || move_frame(x, y, 1) < 0) return -1;
    }
    return 0;
}

static int up(void) {
    batch_t b = {0};
    add(&b, EV_KEY, BTN_TOUCH, 0);
    add(&b, EV_ABS, ABS_PRESSURE, 0);
    add(&b, EV_ABS, ABS_TOOL_WIDTH, 0);
    return send_batch(touch, &b);
}

static int key_event(int fd, int code, int value) {
    batch_t b = {0};
    add(&b, EV_KEY, code, value);
    return send_batch(fd, &b);
}

static int result(unsigned expected_frames) {
    char reply[REMOTE_AUTOMATION_REPLY_MAX];
    if (request(RA_FINISH, expected_frames, 0, 0, 0, 0, reply) < 0) return -1;
    puts(reply);
    fflush(stdout);
    return 0;
}

static int number(const char *s, int low, int high, int *out) {
    char *end;
    if (!s || !*s) return -1;
    for (const char *p = s; *p; p++) if (*p < '0' || *p > '9') return -1;
    errno = 0;
    long value = strtol(s, &end, 10);
    if (errno || *end || value < low || value > high) return -1;
    *out = (int)value;
    return 0;
}

struct segment { int x, y, ms; };

static int touch_action(int sx, int sy, const struct segment *segments, unsigned n,
                        int hold, int still) {
    char reply[REMOTE_AUTOMATION_REPLY_MAX];
    int ex = n ? segments[n - 1].x : sx, ey = n ? segments[n - 1].y : sy;
    if (touch_init() < 0 || wait_ready() < 0 ||
        request(RA_BEGIN_TOUCH, sx, sy, ex, ey, 0, reply) < 0 || touch_init() < 0) return -1;
    if (down(sx, sy) < 0 || sleep_ms(hold) < 0) return -1;
    for (unsigned i = 0; i < n; i++) {
        if (segments[i].x == x && segments[i].y == y && segments[i].ms > 0) {
            if (still_for(segments[i].ms) < 0) return -1;
        } else if (move_to(segments[i].x, segments[i].y, segments[i].ms) < 0) return -1;
    }
    if (still > 0 && still_for(still) < 0) return -1;
    if (up() < 0) return -1;
    return result(frames);
}

static int key_action(int code, int ms, int rf) {
    char reply[REMOTE_AUTOMATION_REPLY_MAX];
    int cap = code == 102 || code == 364;
    if (cap && touch < 0) touch = find_device("Clearpad");
    if (!cap && buttons < 0) buttons = find_device("msp430");
    int fd = cap ? touch : buttons;
    unsigned char bits[(KEY_MAX + 8) / 8] = {0};
    if (fd < 0 || ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(bits)), bits) < 0 ||
        !(bits[code / 8] & (1u << (code % 8)))) {
        fprintf(stderr, "ui_inject: key %d is unavailable\n", code);
        return -1;
    }
    if (wait_ready() < 0 || request(RA_BEGIN_KEY, code, 0, 0, 0, rf, reply) < 0) return -1;
    if (key_event(fd, code, 1) < 0 || sleep_ms(ms) < 0 || key_event(fd, code, 0) < 0) return -1;
    return result(0);
}

/* Validate a complete line and execute only high-level, paired input actions.
 * Discrete path segments are a single contact and have one final receipt. */
static int execute(int n, char **v, int rf) {
    int sx, sy, ms = 60, still = 0;
    struct segment segments[MAX_SEGMENTS];
    if (n == 0) return -1;
    if (!strcmp(v[0], "go") && (n == 2 || n == 3)) {
        int target, device = 0;
        char reply[REMOTE_AUTOMATION_REPLY_MAX];
        if (number(v[1], RA_DEST_ACTIVITIES, RA_DEST_DEVICE, &target) ||
            (target == RA_DEST_DEVICE ? n != 3 || number(v[2], 0, 65535, &device) : n != 2)) return -1;
        if (wait_ready() < 0 || request(RA_JUMP, target, device, 0, 0, 0, reply) < 0) return -1;
        if (!strstr(reply, "\"status\":\"jumped\"")) return -1;
        puts(reply);
        fflush(stdout);
        return 0;
    }
    if ((!strcmp(v[0], "tap") && (n == 3 || n == 4)) || (!strcmp(v[0], "hold") && n == 4)) {
        if (number(v[1], 0, WIDTH - 1, &sx) || number(v[2], 0, HEIGHT - 1, &sy) ||
            (n == 4 && number(v[3], 20, REMOTE_AUTOMATION_MAX_MS, &ms))) return -1;
        return touch_action(sx, sy, NULL, 0, ms, 0);
    }
    if (!strcmp(v[0], "swipe") && n >= 5 && n <= 7) {
        ms = 250;
        if (number(v[1], 0, WIDTH - 1, &sx) || number(v[2], 0, HEIGHT - 1, &sy) ||
            number(v[3], 0, WIDTH - 1, &segments[0].x) || number(v[4], 0, HEIGHT - 1, &segments[0].y) ||
            (n >= 6 && number(v[5], 20, REMOTE_AUTOMATION_MAX_MS, &ms)) ||
            (n == 7 && number(v[6], 0, REMOTE_AUTOMATION_MAX_MS, &still))) return -1;
        if (still && still < 100) still = 100;
        if (ms + still + FRAME_MS > REMOTE_AUTOMATION_MAX_MS) return -1;
        segments[0].ms = ms;
        return touch_action(sx, sy, segments, 1, FRAME_MS, still);
    }
    if (!strcmp(v[0], "path") && n >= 6 && (n - 3) % 3 == 0 && (n - 3) / 3 <= MAX_SEGMENTS) {
        if (number(v[1], 0, WIDTH - 1, &sx) || number(v[2], 0, HEIGHT - 1, &sy)) return -1;
        unsigned count = (n - 3) / 3;
        int total = FRAME_MS;
        for (unsigned i = 0; i < count; i++) {
            int j = 3 + 3 * i;
            if (number(v[j], 0, WIDTH - 1, &segments[i].x) || number(v[j+1], 0, HEIGHT - 1, &segments[i].y) ||
                number(v[j+2], 0, REMOTE_AUTOMATION_MAX_MS, &segments[i].ms)) return -1;
            total += segments[i].ms;
        }
        if (total > REMOTE_AUTOMATION_MAX_MS) return -1;
        return touch_action(sx, sy, segments, count, FRAME_MS, 0);
    }
    if (!strcmp(v[0], "key") && (n == 2 || n == 3)) {
        int code;
        if (number(v[1], 0, KEY_MAX, &code) ||
            (n == 3 && number(v[2], 20, REMOTE_AUTOMATION_MAX_MS, &ms))) return -1;
        return key_action(code, ms, rf);
    }
    if (!strcmp(v[0], "state") && n == 1) {
        char reply[REMOTE_AUTOMATION_REPLY_MAX];
        if (simple_request(RA_STATE, reply) < 0) return -1;
        puts(reply);
        fflush(stdout);
        return 0;
    }
    if (!strcmp(v[0], "sleep") && n == 2) {
        if (number(v[1], 0, REMOTE_AUTOMATION_MAX_MS, &ms) || sleep_ms(ms) < 0) return -1;
        char *state_cmd[] = {"state"};
        return execute(1, state_cmd, rf);
    }
    fprintf(stderr, "ui_inject: invalid action or arguments\n");
    return -1;
}

static int read_exact(int fd, unsigned char *buf, size_t len, off_t offset) {
    size_t done = 0;
    while (done < len) {
        ssize_t n = pread(fd, buf + done, len - done, offset + (off_t)done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0 || interrupted) return -1;
        done += (size_t)n;
    }
    return 0;
}

static bool same_page(const struct fb_var_screeninfo *a, const struct fb_var_screeninfo *b) {
    return a->xoffset == b->xoffset && a->yoffset == b->yoffset && a->xres == b->xres &&
           a->yres == b->yres && a->xres_virtual == b->xres_virtual && a->yres_virtual == b->yres_virtual &&
           a->bits_per_pixel == b->bits_per_pixel;
}

static int shot(void) {
    if (wait_ready() < 0) return -1;
    int fd = open("/dev/fb0", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    unsigned char *buf = malloc(WIDTH * HEIGHT * 2);
    struct fb_var_screeninfo var, after;
    struct fb_fix_screeninfo fix;
    int rc = -1;
    for (int attempt = 0; buf && attempt < 3; attempt++) {
        if (ioctl(fd, FBIOGET_VSCREENINFO, &var) < 0 || ioctl(fd, FBIOGET_FSCREENINFO, &fix) < 0) break;
        uint64_t start = (uint64_t)var.yoffset * fix.line_length + (uint64_t)var.xoffset * 2;
        uint64_t end = start + (HEIGHT - 1) * (uint64_t)fix.line_length + WIDTH * 2;
        if (var.xres != WIDTH || var.yres != HEIGHT || var.bits_per_pixel != 16 ||
            var.red.offset != 11 || var.red.length != 5 || var.green.offset != 5 || var.green.length != 6 ||
            var.blue.offset != 0 || var.blue.length != 5 ||
            var.xres_virtual < WIDTH || var.yres_virtual < HEIGHT ||
            var.xoffset > var.xres_virtual - WIDTH || var.yoffset > var.yres_virtual - HEIGHT ||
            (uint64_t)(var.xoffset + WIDTH) * 2 > fix.line_length || end > fix.smem_len) {
            fprintf(stderr, "ui_inject: unexpected framebuffer geometry or format\n");
            break;
        }
        int read_failed = 0;
        if (fix.line_length == WIDTH * 2) read_failed = read_exact(fd, buf, WIDTH * HEIGHT * 2, (off_t)start);
        else for (unsigned row = 0; row < HEIGHT && !read_failed; row++)
            read_failed = read_exact(fd, buf + row * WIDTH * 2, WIDTH * 2, (off_t)(start + row * (uint64_t)fix.line_length));
        if (read_failed || ioctl(fd, FBIOGET_VSCREENINFO, &after) < 0) break;
        if (same_page(&var, &after)) {
            fprintf(stderr, "shot %ux%u RGB565 stride %u yoffset %u\n", var.xres, var.yres, fix.line_length, var.yoffset);
            rc = fwrite(buf, 1, WIDTH * HEIGHT * 2, stdout) == WIDTH * HEIGHT * 2 && fflush(stdout) == 0 ? 0 : -1;
            break;
        }
        if (sleep_ms(40) < 0 || wait_ready() < 0) break;
    }
    if (rc) fprintf(stderr, "ui_inject: failed to capture a stable framebuffer page\n");
    free(buf);
    close(fd);
    return rc;
}

int main(int argc, char **argv) {
    struct sigaction sa = { .sa_handler = on_signal };
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);
    int rf = argc > 1 && !strcmp(argv[1], "--rf");
    if (rf) { argc--; argv++; }
    if (argc == 2 && !strcmp(argv[1], "version")) { puts("remote-ui-automation-v1"); return 0; }
    if (argc < 2) {
        fprintf(stderr, "usage: ui_inject [--rf] run|tap|hold|swipe|path|key|go|state|shot\n");
        return 2;
    }
    int rc = 1;
    char reply[REMOTE_AUTOMATION_REPLY_MAX];
    if (argc == 2 && !strcmp(argv[1], "state")) {
        if (connect_ui() == 0 && simple_request(RA_STATE, reply) == 0) { puts(reply); rc = 0; }
    } else if (acquire() == 0) {
        if (argc == 2 && !strcmp(argv[1], "run")) {
            char line[1024];
            rc = 0;
            while (fgets(line, sizeof(line), stdin)) {
                char *v[MAX_ARGS + 1];
                int n = 0;
                if (!strchr(line, '\n') && !feof(stdin)) { rc = 1; break; }
                for (char *token = strtok(line, " \t\r\n"); token; token = strtok(NULL, " \t\r\n")) {
                    if (n == MAX_ARGS) { n++; break; }
                    v[n++] = token;
                }
                if (interrupted || n == 0 || n > MAX_ARGS || execute(n, v, rf) < 0) { rc = 1; break; }
            }
            if (ferror(stdin)) rc = 1;
        } else if (argc == 2 && !strcmp(argv[1], "shot")) {
            rc = shot() < 0;
        } else {
            rc = execute(argc - 1, argv + 1, rf) < 0;
        }
        if (rc || interrupted) simple_request(RA_ABORT, reply);
        else if (simple_request(RA_RELEASE, reply) < 0) rc = 1;
    }
    if (control >= 0) close(control);
    if (touch >= 0) close(touch);
    if (buttons >= 0) close(buttons);
    return rc || interrupted ? 1 : 0;
}
