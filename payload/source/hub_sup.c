/*
 * hub_sup.c - supervisor of the Hub's services on the Linux 6.18 system, in place of two shells
 * that stay in memory: the loop of init.sh (section 6) and run_monitor of network_monitor.sh.
 *
 * build/kernel6/rc.sh (PID 1) chooses it for a boot (/tmp/harmony_sup), starts it when init.sh
 * says so (/tmp/harmony_sup_go) and again when it ends; five quick ends, and the loop of init.sh
 * takes over. The services go on without it, and the next one finds them. It does what that loop
 * does (change both), except what its boots never have: a Bluetooth adapter besides "default",
 * the kernel's Bluetooth, and the stock kernel's USB side. The hardware watchdog stays BusyBox's.
 *
 * Nothing here waits for a script: each runs as a child with a time limit.
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <glob.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#ifndef SUP_ROOT /* tests/test_hub_sup.py: a folder in place of / */
#define SUP_ROOT ""
#endif
#ifndef SUP_TICK /* half seconds between two rounds (also one when a child ended) */
#define SUP_TICK 6
#endif
#define TMP(x)  SUP_ROOT "/tmp/" x
#define DATA(x) SUP_ROOT "/data/harmony/" x

#define INIT_LOG       TMP("harmony-init.log")
#define NET_LOG        TMP("harmony-network.log")
#define BT_LOCK        TMP("hub_btstack.lock")
#define BT_ADAPTERS    DATA("config/bt_adapters.json")
#define ETH_CONF       DATA("ethernet.conf")
#define NET_MARK       TMP("harmony_net_sup")
#define CC2544_RESET   SUP_ROOT "/sys/bus/spi/devices/spi0.1/reset"
#define USB_ROLE       SUP_ROOT "/sys/bus/platform/devices/1b000000.usb/ci_hdrc.0/role"

#define BT_LOCK_MAX_S  120  /* a helper that ended without removing its lock */
#define PSKEYS_MAX_S   60
#define NET_MAX_S      180  /* a cycle may wait for DHCP and a Wi-Fi driver */
#define NET_SLOW_S     30
#define NET_FAST_S     3

typedef struct {
    const char *name;
    const char *argv[7];
    pid_t pid;
    time_t started, retry_at;
    int backoff;
    bool planned; /* ended with exit code 0: again at once (hub_btstack after a bt_page from another address) */
} svc_t;

/* A script: pid while it runs, then done and its exit code */
typedef struct {
    pid_t pid;
    time_t started;
    bool done;
    int rc;
} job_t;

static svc_t s_usbwifi = { .name = "hub_usbwifi", .argv = { DATA("bin/hub_usbwifi") }, .backoff = 5 };
static svc_t s_daemon  = { .name = "hub_daemon",  .argv = { DATA("bin/hub_daemon"), "8089" }, .backoff = 5 };
static svc_t s_rf      = { .name = "hub_rf",      .argv = { DATA("bin/hub_rf") }, .backoff = 5 };
static svc_t s_bt      = { .name = "hub_btstack", .argv = { DATA("bin/hub_btstack"), "--bcsp", "/dev/ttyS0", "--bcsp-baud", "115200" }, .backoff = 5 };
static job_t s_pskeys, s_net;
static volatile sig_atomic_t s_term;

static void on_term(int sig) { (void)sig; s_term = 1; }

static time_t mono_s(void) {
    struct timespec ts = { 0 };
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec;
}

static void nap_ms(long ms) {
    struct timespec ts = { ms / 1000, (ms % 1000) * 1000000L };
    nanosleep(&ts, NULL);
}

__attribute__((format(printf, 1, 2)))
static void sup_log(const char *fmt, ...) {
    FILE *f = fopen(INIT_LOG, "a");
    if (!f) return;
    time_t t = time(NULL);
    char when[40] = "";
    struct tm tm;
    if (localtime_r(&t, &tm)) strftime(when, sizeof(when), "%a %b %e %H:%M:%S %Z %Y", &tm);
    fprintf(f, "%s ", when);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

static bool exists(const char *path) { return access(path, F_OK) == 0; }

/* The start of a small file, without its last newline */
static const char *slurp(const char *path, char *buf, size_t len) {
    size_t n = 0;
    FILE *f = fopen(path, "r");
    if (f) {
        n = fread(buf, 1, len - 1, f);
        fclose(f);
    }
    buf[n] = '\0';
    while (n > 0 && isspace((unsigned char)buf[n - 1])) buf[--n] = '\0';
    return buf;
}

/* Changes when the file does, or is made or removed */
static long long file_sig(const char *path) {
    struct stat st;
    if (stat(path, &st) != 0) return 0;
    return ((long long)st.st_mtim.tv_sec * 1000003 + st.st_mtim.tv_nsec) * 31 + (long long)st.st_ino * 7 + (long long)st.st_size + 1;
}

/* --- processes --- */

/* The process runs bin: its command line, which init.sh starts with the same path (a program
 * started by hand has its name alone; argv[1] is for a script). A zombie has none. */
static bool runs(pid_t pid, const char *bin, const char *name) {
    char path[40], cmd[256];
    snprintf(path, sizeof(path), "/proc/%d/cmdline", (int)pid);
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    ssize_t n = read(fd, cmd, sizeof(cmd) - 1);
    close(fd);
    if (n <= 0) return false;
    cmd[n] = '\0';
    size_t a0 = strlen(cmd) + 1;
    return strcmp(cmd, bin) == 0 || strcmp(cmd, name) == 0 || ((ssize_t)a0 < n && strcmp(cmd + a0, bin) == 0);
}

/* The first process of the service, or with sig all of them signalled */
static pid_t svc_find(const svc_t *s, int sig) {
    pid_t found = 0;
    DIR *d = opendir("/proc");
    if (!d) return 0;
    for (struct dirent *e; (e = readdir(d)) != NULL && (sig || !found);) {
        pid_t p = isdigit((unsigned char)e->d_name[0]) ? (pid_t)atoi(e->d_name) : 0;
        if (p <= 1 || p == getpid() || !runs(p, s->argv[0], s->name)) continue;
        found = p;
        if (sig) kill(p, sig);
    }
    closedir(d);
    return found;
}

static pid_t spawn(const char *const *argv, const char *log, bool group) {
    pid_t pid = fork();
    if (pid != 0) return pid > 0 ? pid : 0;
    if (group) setsid();
    signal(SIGTERM, SIG_DFL);
    signal(SIGPIPE, SIG_DFL);
    int in = open("/dev/null", O_RDONLY);
    int out = open(log, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (in >= 0) dup2(in, 0);
    if (out >= 0) { dup2(out, 1); dup2(out, 2); }
    for (int fd = 3; fd < 16; fd++) close(fd);
    execv(argv[0], (char *const *)argv);
    _exit(127);
}

static void job_start(job_t *j, const char *const *argv, const char *log) {
    j->done = false;
    j->started = mono_s();
    j->pid = spawn(argv, log, true);
}

/* A script that runs too long is ended with all it started */
static void job_limit(job_t *j, const char *what, int max_s) {
    if (j->pid == 0 || mono_s() - j->started < max_s) return;
    sup_log("%s still runs after %d s: ended", what, max_s);
    kill(-j->pid, SIGKILL);
    j->started = mono_s(); /* once: reap() sees it go */
}

static bool reap(void) {
    bool any = false;
    int st;
    for (pid_t p; (p = waitpid(-1, &st, WNOHANG)) > 0; any = true) {
        for (job_t *const *j = (job_t *const[]){ &s_pskeys, &s_net, NULL }; *j; j++) {
            if ((*j)->pid != p) continue;
            (*j)->pid = 0;
            (*j)->done = true;
            (*j)->rc = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
        }
        if (s_bt.pid == p) s_bt.planned = WIFEXITED(st) && WEXITSTATUS(st) == 0;
    }
    return any;
}

/* --- services --- */

static void svc_reset(svc_t *s) {
    s->pid = 0;
    s->started = s->retry_at = 0;
    s->backoff = 5;
}

static void svc_stop(svc_t *s, const char *why) {
    if (svc_find(s, SIGTERM)) {
        sup_log("%s, stopping %s...", why, s->name);
        for (int i = 0; i < 10 && svc_find(s, 0); i++) { nap_ms(100); reap(); }
        svc_find(s, SIGKILL);
    }
    svc_reset(s);
}

/* One that failed (to start, or after it ran): later, and each time longer, up to 80 s */
static void svc_later(svc_t *s, time_t now) {
    s->retry_at = now + s->backoff;
    if (s->backoff < 60) s->backoff *= 2;
}

/* It does not run and it is time to start it */
static bool svc_due(svc_t *s, time_t now) {
    if (access(s->argv[0], X_OK) != 0) return false;
    if (!s->pid || !runs(s->pid, s->argv[0], s->name)) s->pid = svc_find(s, 0);
    if (s->started && now - s->started >= 60) s->backoff = 5;
    if (s->pid) {
        if (!s->started) s->started = now;
        return false;
    }
    if (s->started && s->planned) {
        sup_log("%s ended, starting it again", s->name);
        s->planned = false;
        s->started = s->retry_at = 0;
    } else if (s->started) {
        sup_log("%s exited, retry in %ds", s->name, s->backoff);
        svc_later(s, now);
        s->started = 0;
    }
    return now >= s->retry_at;
}

static void svc_start(svc_t *s, time_t now) {
    sup_log("Starting %s...", s->name);
    s->pid = spawn(s->argv, INIT_LOG, false);
    s->started = now;
}

/* Wi-Fi setup over USB: only with the port a USB device, and not turned off in ethernet.conf */
static bool usbwifi_wanted(void) {
    char buf[64], line[160];
    if (strcmp(slurp(TMP("harmony_usb_port_mode"), buf, sizeof(buf)), "device") != 0 ||
        strcmp(slurp(USB_ROLE, buf, sizeof(buf)), "host") == 0) return false;
    bool on = true;
    FILE *f = fopen(ETH_CONF, "r");
    while (f && on && fgets(line, sizeof(line), f)) {
        char *w = line;
        for (const char *r = line; *r; r++) if (!strchr(" \t\r\n\"", *r)) *w++ = *r;
        *w = '\0';
        on = strcmp(line, "USB_WIFI_SETUP=0") != 0;
    }
    if (f) fclose(f);
    return on;
}

static void usbwifi_tick(time_t now) {
    if (!usbwifi_wanted()) svc_stop(&s_usbwifi, "USB Wi-Fi setup off or the port not a USB device");
    else if (svc_due(&s_usbwifi, now)) svc_start(&s_usbwifi, now);
}

/* hub_btstack has the UART to itself. The chip gets its PSKEYs before each start: it may have been
 * reset (GPIO 15, shared with the CC2544), or used by a helper such as ps5-wake, which holds the
 * lock for as long and may leave hciattach behind (bt_pskeys.sh ends that one). */
static void bt_tick(time_t now) {
    static const char *const keys[] = { "/bin/sh", DATA("bt_pskeys.sh"), NULL };
    static long long adapters = -1;
    static time_t locked_at;

    job_limit(&s_pskeys, "bt_pskeys.sh", PSKEYS_MAX_S);
    if (exists(DATA("bt_disabled.conf"))) {
        svc_stop(&s_bt, "Bluetooth turned off");
        s_pskeys.done = false;
        return;
    }
    long long sig = file_sig(BT_ADAPTERS);
    if (adapters != -1 && sig != adapters) svc_stop(&s_bt, "bt_adapters.json changed");
    adapters = sig;

    if (exists(BT_LOCK)) {
        if (!locked_at) locked_at = now;
        if (now - locked_at < BT_LOCK_MAX_S) {
            s_pskeys.done = false;
            if (!svc_find(&s_bt, 0)) svc_reset(&s_bt);
            return;
        }
        sup_log("%s older than %d s, removing it", BT_LOCK, BT_LOCK_MAX_S);
        unlink(BT_LOCK);
    }
    locked_at = 0;
    if (s_pskeys.pid || !svc_due(&s_bt, now)) return;
    if (!s_pskeys.done) {
        job_start(&s_pskeys, keys, INIT_LOG);
        return;
    }
    s_pskeys.done = false;
    if (s_pskeys.rc == 0) {
        svc_start(&s_bt, now);
    } else {
        sup_log("Bluetooth chip not ready, retry in %ds", s_bt.backoff);
        svc_later(&s_bt, now);
    }
}

/* The CC2544 answers only 0xff (#1146): a reset on GPIO 15, which also resets the Bluetooth chip,
 * so its programs end first. Twice a boot, 60 s apart, not while a helper uses that chip. */
static void rf_reset_tick(time_t now) {
    static int resets;
    static time_t after;
    char buf[32];
    if (resets >= 2 || now < after || exists(BT_LOCK) || access(CC2544_RESET, W_OK) != 0) return;
    int bad = atoi(slurp(CC2544_RESET, buf, sizeof(buf)));
    if (bad < 10) return;
    after = now + 60;
    sup_log("CC2544 stuck (bad_0xff=%d): coordinated GPIO 15 reset (%d/2)...", bad, ++resets);
    svc_stop(&s_bt, "CC2544 reset");
    svc_stop(&s_rf, "CC2544 reset");
    if (s_pskeys.pid) kill(-s_pskeys.pid, SIGKILL);
    FILE *f = fopen(CC2544_RESET, "w");
    if (f) { fputs("1\n", f); fclose(f); }
}

static void rf_tick(time_t now) {
    if (exists(DATA("rf_disabled.conf"))) { svc_stop(&s_rf, "RF turned off"); return; }
    rf_reset_tick(now);
    if (!svc_due(&s_rf, now)) return;
    glob_t g;
    if (glob(TMP("icon_push.*"), 0, NULL, &g) == 0) {
        for (size_t i = 0; i < g.gl_pathc; i++) unlink(g.gl_pathv[i]);
        globfree(&g);
    }
    svc_start(&s_rf, now);
}

/* --- network --- */

/* The link of every Ethernet interface, and the mark start_monitor of network_monitor.sh makes */
static long long net_sig(void) {
    long long sig = file_sig(NET_MARK);
    DIR *d = opendir(SUP_ROOT "/sys/class/net");
    for (struct dirent *e; d && (e = readdir(d)) != NULL;) {
        if (strncmp(e->d_name, "eth", 3) != 0 && strncmp(e->d_name, "usb", 3) != 0) continue;
        char path[sizeof(SUP_ROOT) + 300], up[8];
        snprintf(path, sizeof(path), "%s/sys/class/net/%s/carrier", SUP_ROOT, e->d_name);
        long long h = slurp(path, up, sizeof(up))[0] == '1' ? 5 : 3;
        for (const char *c = e->d_name; *c; c++) h = h * 131 + *c;
        sig += h; /* a sum: the order of the folder does not matter */
    }
    if (d) closedir(d);
    return sig;
}

/* network_manager.sh check_once, one cycle of run_monitor: each 30 s, and each 3 s after one that
 * found something wrong or when a link changed. Not before the network is set up at boot, nor
 * while new settings are applied: only while the mark is there. */
static void net_tick(time_t now) {
    static const char *script = DATA("network_manager.sh");
    static long long sig;
    static time_t next, last;
    job_limit(&s_net, "network_manager.sh check_once", NET_MAX_S);
    if (s_net.done) {
        s_net.done = false;
        next = s_net.started + (s_net.rc == 0 ? NET_SLOW_S : NET_FAST_S);
    }
    if (!exists(NET_MARK)) return;
    long long is = net_sig();
    if (is != sig) next = s_net.started + NET_FAST_S;
    if (s_net.pid || now < next) return;
    sig = is;
    char cycles[16];
    long n = last ? (long)(now - last) / 3 : 1;
    snprintf(cycles, sizeof(cycles), "%ld", n < 1 ? 1 : n > 10 ? 10 : n);
    last = now;
    job_start(&s_net, (const char *const[]){ "/bin/sh", script, "check_once", cycles, NULL }, NET_LOG);
}

/* --- logs --- */

/* cap_log of init.sh: over 64 KB (256 KB at Developer and Debug) the last 16 KB (64) go to
 * <log>.1, which GET /api/logs reads, and the log starts over */
static void cap_log(const char *path) {
    char buf[1024], old[sizeof(SUP_ROOT) + 64];
    int level = atoi(slurp(DATA("config/log_level"), buf, sizeof(buf)));
    bool big = level == 2 || level == 3 || exists(DATA("debug_logging.conf"));
    long keep = big ? 65536 : 16384;
    struct stat st;
    if (stat(path, &st) != 0 || st.st_size <= (big ? 262144 : 65536)) return;
    snprintf(old, sizeof(old), "%s.1", path);
    FILE *in = fopen(path, "r"), *out = fopen(old, "w");
    if (in && out && fseek(in, -keep, SEEK_END) == 0)
        for (size_t n; (n = fread(buf, 1, sizeof(buf), in)) > 0;) fwrite(buf, 1, n, out);
    if (in) fclose(in);
    if (out) fclose(out);
    if (truncate(path, 0) != 0) return;
    FILE *f = fopen(path, "a");
    if (f) {
        fprintf(f, "log capped: was %ld bytes, last %ld KB in %s\n", (long)st.st_size, keep / 1024, old);
        fclose(f);
    }
}

static bool stopped(void) { return s_term || exists(TMP("harmony_stop")) || !exists(TMP("harmony_sup_go")); }

int main(void) {
    signal(SIGTERM, on_term);
    signal(SIGINT, on_term);
    signal(SIGPIPE, SIG_IGN);
    signal(SIGHUP, SIG_IGN); /* and the services, as from init.sh */
    sup_log("hub_sup started");

    time_t logs_at = 0;
    while (!stopped()) {
        time_t now = mono_s();
        usbwifi_tick(now);
        if (svc_due(&s_daemon, now)) svc_start(&s_daemon, now);
        bt_tick(now);
        rf_tick(now);
        net_tick(now);
        if (now >= logs_at) {
            cap_log(INIT_LOG);
            cap_log(NET_LOG);
            logs_at = now + 20;
        }
        for (int i = 0; i < SUP_TICK && !stopped(); i++) {
            nap_ms(500);
            if (reap()) break;
        }
    }
    /* what a script holds (the UART, a count) is not left to one nobody waits for */
    if (s_pskeys.pid) kill(-s_pskeys.pid, SIGKILL);
    sup_log("hub_sup stopped");
    return 0;
}
