/*
 * hub_sup.c - Lightweight C supervisor & watchdog for Harmony-NG Hubs.
 *
 * Replaces three always-resident processes on 64 MiB MIPS Hubs:
 *   - busybox watchdog -T 15 -t 5 /dev/watchdog (~68 kB anon)
 *   - init.sh background supervisor loop (~184 kB anon)
 *   - network_manager.sh run_monitor loop (~244 kB anon)
 *
 * Pats /dev/watchdog, supervises hub_daemon / hub_rf / hub_btstack with
 * exponential backoff (5s -> 60s), caps /tmp logs, and watches Ethernet
 * carrier / state files so network_manager.sh only runs on link transitions.
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <linux/watchdog.h>

#define SUP_LOG_PATH       "/tmp/harmony-init.log"
#define NET_LOG_PATH       "/tmp/harmony-network.log"
#define BT_LOG_PATH        "/tmp/hub-btstack.log"
#define SUP_PID_FILE       "/tmp/harmony_supervisors.pid"
#define STOP_FLAG          "/tmp/harmony_stop"
#define BT_DISABLED_FILE   "/data/harmony/bt_disabled.conf"
#define BT_KERNEL_HCI_OPT  "/data/harmony/bt_use_kernel_hci"
#define BT_USB_ADAPTER     "/tmp/harmony_bt_adapter"
#define BT_PSKEYS_FILE     "/tmp/pskeys.psr"
#define BT_PSKEYS_LOADED   "/tmp/bcsp_pskeys.loaded"
#define BT_LOCK_FILE       "/tmp/hub_btstack.lock"
#define BT_ADAPTERS_FILE   "/data/harmony/config/bt_adapters.json"
#define SETTINGS_FILE      "/data/harmony/config/settings.json"
#define ETH_CONF_FILE      "/data/harmony/ethernet.conf"
#define NET_STATE_FILE     "/tmp/harmony_active_net_state"
#define NET_TRIAL_FILE     "/tmp/harmony_eth_trial"
#define WPA_CONF_FILE      "/etc/wpa_supplicant.conf"
#define DAEMON_BIN         "/data/harmony/bin/hub_daemon"
#define RF_BIN             "/data/harmony/bin/hub_rf"
#define BT_BIN             "/data/harmony/bin/hub_btstack"
#define NET_MGR_SCRIPT_1   "/data/harmony/scripts/network_manager.sh"
#define NET_MGR_SCRIPT_2   "/data/harmony/network_manager.sh"

typedef struct {
    const char *name;
    const char *bin;
    const char *arg1;
    const char *arg2;
    const char *arg3;
    const char *arg4;
    pid_t pid;
    time_t started_at;
    time_t retry_at;
    int backoff_s;
} svc_t;

static volatile sig_atomic_t g_stop = 0;
static volatile sig_atomic_t g_net_kick = 0;
static int g_wd_fd = -1;
static bool g_no_watchdog = false;

static void on_term(int sig) {
    (void)sig;
    g_stop = 1;
}

static void on_usr1(int sig) {
    (void)sig;
    g_net_kick = 1;
}

static time_t mono_s(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) return ts.tv_sec;
    return time(NULL);
}

static void sup_log(const char *msg) {
    int fd = open(SUP_LOG_PATH, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0) return;
    time_t t = time(NULL);
    struct tm tm;
    char ts[32];
    if (localtime_r(&t, &tm)) strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm);
    else snprintf(ts, sizeof(ts), "%ld", (long)t);
    char line[384];
    int n = snprintf(line, sizeof(line), "%s [hub_sup] %s\n", ts, msg);
    if (n > 0) {
        if ((size_t)n > sizeof(line)) n = (int)sizeof(line);
        (void)!write(fd, line, (size_t)n);
    }
    close(fd);
}

static bool read_line(const char *path, char *buf, size_t len) {
    buf[0] = '\0';
    FILE *f = fopen(path, "r");
    if (!f) return false;
    bool ok = fgets(buf, (int)len, f) != NULL;
    fclose(f);
    if (ok) {
        size_t n = strlen(buf);
        while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r' || buf[n - 1] == ' ')) {
            buf[--n] = '\0';
        }
    }
    return ok;
}

static bool file_exists(const char *path) {
    struct stat st;
    return stat(path, &st) == 0;
}

static time_t file_mtime(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 ? st.st_mtime : 0;
}

static void wd_open(void) {
    if (g_no_watchdog || g_wd_fd >= 0) return;
    g_wd_fd = open("/dev/watchdog", O_WRONLY | O_CLOEXEC);
    if (g_wd_fd < 0) return;
    int tmo = 15;
    (void)ioctl(g_wd_fd, WDIOC_SETTIMEOUT, &tmo);
}

static void wd_pet(void) {
    if (g_wd_fd < 0) return;
    (void)!write(g_wd_fd, "\0", 1);
}

static void wd_close_magic(void) {
    if (g_wd_fd < 0) return;
    (void)!write(g_wd_fd, "V", 1);
    close(g_wd_fd);
    g_wd_fd = -1;
}

static bool pid_matches_exe_or_name(pid_t pid, const char *name, const char *bin) {
    if (pid <= 1) return false;
    char path[64], buf[256];
    snprintf(path, sizeof(path), "/proc/%d/exe", (int)pid);
    ssize_t n = readlink(path, buf, sizeof(buf) - 1);
    if (n > 0) {
        buf[n] = '\0';
        if (bin && strcmp(buf, bin) == 0) return true;
    }
    snprintf(path, sizeof(path), "/proc/%d/comm", (int)pid);
    if (read_line(path, buf, sizeof(buf)) && name && strcmp(buf, name) == 0) return true;
    return false;
}

static pid_t find_proc(const char *name, const char *bin) {
    DIR *d = opendir("/proc");
    if (!d) return -1;
    struct dirent *de;
    pid_t found = -1;
    while ((de = readdir(d)) != NULL) {
        if (!isdigit((unsigned char)de->d_name[0])) continue;
        pid_t p = (pid_t)atoi(de->d_name);
        if (pid_matches_exe_or_name(p, name, bin)) {
            found = p;
            break;
        }
    }
    closedir(d);
    return found;
}

static void reap_children(void) {
    int st;
    while (waitpid(-1, &st, WNOHANG) > 0) {
    }
}

static void kill_proc_name(const char *name, int sig) {
    DIR *d = opendir("/proc");
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (!isdigit((unsigned char)de->d_name[0])) continue;
        pid_t p = (pid_t)atoi(de->d_name);
        if (pid_matches_exe_or_name(p, name, NULL)) {
            kill(p, sig);
        }
    }
    closedir(d);
}

static pid_t spawn_svc(const svc_t *s, const char *log_path) {
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        int fd_in = open("/dev/null", O_RDONLY);
        if (fd_in >= 0) {
            dup2(fd_in, STDIN_FILENO);
            if (fd_in > 2) close(fd_in);
        }
        int fd_out = open(log_path ? log_path : "/dev/null", O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (fd_out >= 0) {
            dup2(fd_out, STDOUT_FILENO);
            dup2(fd_out, STDERR_FILENO);
            if (fd_out > 2) close(fd_out);
        }
        const char *argv[6];
        int argc = 0;
        argv[argc++] = s->bin;
        if (s->arg1 && s->arg1[0]) argv[argc++] = s->arg1;
        if (s->arg2 && s->arg2[0]) argv[argc++] = s->arg2;
        if (s->arg3 && s->arg3[0]) argv[argc++] = s->arg3;
        if (s->arg4 && s->arg4[0]) argv[argc++] = s->arg4;
        argv[argc] = NULL;
        execv(s->bin, (char *const *)argv);
        _exit(127);
    }
    return pid;
}

static int run_short(const char *bin, const char *arg1, const char *arg2, const char *log_path);

static bool bt_use_userspace_bcsp(void) {
    return !file_exists(BT_KERNEL_HCI_OPT) &&
           !file_exists(BT_USB_ADAPTER) &&
           access("/dev/ttyS0", R_OK | W_OK) == 0;
}

/* Generates /tmp/pskeys.psr from stock /lib/firmware/csr8811-*.psr + ath0 MAC if missing,
 * and loads it once per boot so the CSR8811 switches from 38400 ROM baud to 115200.
 * Never uses blocking popen(): every child waits via run_short() which pets /dev/watchdog. */
static bool bt_prepare_bcsp_pskeys(void) {
    if (file_exists(BT_PSKEYS_LOADED)) return true;
    /* Never race with an external bccmd (e.g. legacy rcS.local) on /dev/ttyS0 */
    if (find_proc("bccmd", NULL) > 0) return false;

    if (!file_exists(BT_PSKEYS_FILE)) {
        char mac[32] = "";
        if (!read_line("/sys/class/net/ath0/address", mac, sizeof(mac))) return false;
        unsigned m[6];
        if (sscanf(mac, "%x:%x:%x:%x:%x:%x", &m[0], &m[1], &m[2], &m[3], &m[4], &m[5]) != 6) return false;

        /* Identify CSR8811 silicon revision via bounded run_short (pets watchdog) */
        const char *fw = "/lib/firmware/csr8811-a08.psr";
        const char *bname_tmp = "/tmp/bccmd_buildname.txt";
        unlink(bname_tmp);
        (void)run_short("/bin/sh", "-c",
                        "bccmd -t bcsp -b 38400 buildname 2>/dev/null || bccmd -t bcsp buildname 2>/dev/null",
                        bname_tmp);
        char bname[160] = "";
        if (read_line(bname_tmp, bname, sizeof(bname)) && strstr(bname, "A06")) {
            fw = "/lib/firmware/csr8811-a06.psr";
        }
        unlink(bname_tmp);

        FILE *out = fopen(BT_PSKEYS_FILE ".new", "w");
        if (!out) return false;
        FILE *in = fopen(fw, "r");
        if (in) {
            char buf[256];
            size_t r;
            while ((r = fread(buf, 1, sizeof(buf), in)) > 0) fwrite(buf, 1, r, out);
            fclose(in);
        } else {
            /* Minimal fallback board settings if stock firmware file is absent */
            fprintf(out, "&0x01ea = 0x0001 0xc200\n&0x01fe = 0x6590\n&0x01f9 = 0x0001\n&0x2578 = 0x0008\n&0x0246 = 0x0000\n");
        }
        fprintf(out, "\n&0x0001 = 0x%02x 0x%02x%02x 0x%02x 0x%02x%02x\n",
                m[3], m[4], m[5], m[2], m[0], m[1]);
        fclose(out);
        rename(BT_PSKEYS_FILE ".new", BT_PSKEYS_FILE);
    }

    sup_log("Loading CSR8811 pskeys.psr for userspace BCSP...");
    /* Probe baudrate with buildname first so psload never times out per-key at the wrong rate. */
    int rc = run_short("/bin/sh", "-c",
                       "if bccmd -t bcsp -b 38400 buildname >/dev/null 2>&1; then "
                       "bccmd -t bcsp -b 38400 psload -r /tmp/pskeys.psr; "
                       "elif bccmd -t bcsp -b 115200 buildname >/dev/null 2>&1; then "
                       "bccmd -t bcsp -b 115200 psload -r /tmp/pskeys.psr; "
                       "else exit 1; fi",
                       BT_LOG_PATH);
    if (rc != 0) {
        char msg[96];
        snprintf(msg, sizeof(msg), "psload failed (rc=%d), will retry", rc);
        sup_log(msg);
        return false;
    }
    for (int i = 0; i < 4; i++) {
        wd_pet();
        struct timespec req = { .tv_sec = 0, .tv_nsec = 250000000L };
        nanosleep(&req, NULL);
    }
    FILE *mf = fopen(BT_PSKEYS_LOADED, "w");
    if (mf) { fputs("1\n", mf); fclose(mf); }
    return true;
}

static int run_short(const char *bin, const char *arg1, const char *arg2, const char *log_path) {
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        int fd_in = open("/dev/null", O_RDONLY);
        if (fd_in >= 0) {
            dup2(fd_in, STDIN_FILENO);
            if (fd_in > 2) close(fd_in);
        }
        int fd_out = open(log_path ? log_path : "/dev/null", O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (fd_out >= 0) {
            dup2(fd_out, STDOUT_FILENO);
            dup2(fd_out, STDERR_FILENO);
            if (fd_out > 2) close(fd_out);
        }
        if (arg2) execl(bin, bin, arg1, arg2, (char *)NULL);
        else if (arg1) execl(bin, bin, arg1, (char *)NULL);
        else execl(bin, bin, (char *)NULL);
        _exit(127);
    }
    int st = 0;
    for (;;) {
        wd_pet();
        pid_t r = waitpid(pid, &st, WNOHANG);
        if (r == pid) return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
        if (r < 0 && errno != EINTR) return -1;
        struct timespec req = { .tv_sec = 0, .tv_nsec = 250000000L };
        nanosleep(&req, NULL);
    }
}

static void svc_tick(svc_t *s, time_t now, bool enabled) {
    if (!enabled) {
        if (s->pid > 0 && pid_matches_exe_or_name(s->pid, s->name, s->bin)) {
            kill(s->pid, SIGTERM);
            usleep(200000);
            kill(s->pid, SIGKILL);
        } else {
            kill_proc_name(s->name, SIGKILL);
        }
        s->pid = -1;
        s->started_at = 0;
        s->retry_at = 0;
        return;
    }
    if (access(s->bin, X_OK) != 0) return;

    bool alive = (s->pid > 0 && pid_matches_exe_or_name(s->pid, s->name, s->bin));
    if (!alive) {
        pid_t existing = find_proc(s->name, s->bin);
        if (existing > 0) {
            s->pid = existing;
            alive = true;
        }
    }
    if (alive) {
        if (s->started_at > 0) {
            if (now - s->started_at >= 60) s->backoff_s = 5;
        } else {
            s->started_at = now;
        }
        s->retry_at = 0;
        return;
    }

    if (s->started_at > 0) {
        if (now - s->started_at >= 60) s->backoff_s = 5;
        s->retry_at = now + s->backoff_s;
        char msg[160];
        snprintf(msg, sizeof(msg), "%s exited, retry in %ds", s->name, s->backoff_s);
        sup_log(msg);
        if (s->backoff_s < 60) s->backoff_s = s->backoff_s * 2;
        if (s->backoff_s > 60) s->backoff_s = 60;
        s->started_at = 0;
        s->pid = -1;
    }
    if (now >= s->retry_at) {
        const char *log_target = SUP_LOG_PATH;
        if (strcmp(s->name, "hub_btstack") == 0) {
            log_target = BT_LOG_PATH;
            if (bt_use_userspace_bcsp()) {
                if (!bt_prepare_bcsp_pskeys()) {
                    s->retry_at = now + 5;
                    return;
                }
                s->arg1 = "--bcsp";
                s->arg2 = "/dev/ttyS0";
                s->arg3 = "--bcsp-baud";
                s->arg4 = "115200";
            } else {
                s->arg1 = NULL;
                s->arg2 = NULL;
                s->arg3 = NULL;
                s->arg4 = NULL;
            }
        }
        char msg[128];
        snprintf(msg, sizeof(msg), "Starting %s%s...", s->name,
                 (s->arg1 && strcmp(s->arg1, "--bcsp") == 0) ? " (userspace BCSP)" : "");
        sup_log(msg);
        if (strcmp(s->name, "hub_rf") == 0) {
            /* Match init.sh cleanup of stale temp push files */
            DIR *d = opendir("/tmp");
            if (d) {
                struct dirent *de;
                while ((de = readdir(d)) != NULL) {
                    if (strncmp(de->d_name, "icon_push.", 10) == 0) {
                        char p[280];
                        snprintf(p, sizeof(p), "/tmp/%s", de->d_name);
                        unlink(p);
                    }
                }
                closedir(d);
            }
        }
        s->pid = spawn_svc(s, log_target);
        s->started_at = now;
        s->retry_at = 0;
    }
}

static size_t configured_log_cap(void) {
    FILE *f = fopen(SETTINGS_FILE, "r");
    if (!f) return 65536;
    char buf[1024];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = '\0';
    const char *p = strstr(buf, "\"log_level\"");
    if (p) {
        p = strchr(p, ':');
        if (p) {
            int lvl = atoi(p + 1);
            if (lvl >= 2) return 262144;
        }
    }
    return 65536;
}

static void cap_log(const char *path, size_t max_bytes) {
    struct stat st;
    if (stat(path, &st) != 0 || (size_t)st.st_size <= max_bytes) return;
    size_t keep = max_bytes / 2;
    char *buf = malloc(keep);
    if (!buf) return;
    int fd = open(path, O_RDONLY);
    if (fd < 0) { free(buf); return; }
    off_t off = st.st_size - (off_t)keep;
    if (off < 0) off = 0;
    ssize_t got = pread(fd, buf, keep, off);
    close(fd);
    if (got > 0) {
        int wfd = open(path, O_WRONLY | O_TRUNC);
        if (wfd >= 0) {
            (void)!write(wfd, buf, (size_t)got);
            close(wfd);
        }
    }
    free(buf);
}

static bool eth_enabled_conf(void) {
    FILE *f = fopen(ETH_CONF_FILE, "r");
    if (!f) return true;
    char line[128];
    bool en = true;
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "ETH_ENABLED=0", 13) == 0 || strncmp(line, "ETH_ENABLED=\"0\"", 15) == 0) {
            en = false;
        } else if (strncmp(line, "ETH_ENABLED=1", 13) == 0 || strncmp(line, "ETH_ENABLED=\"1\"", 15) == 0) {
            en = true;
        }
    }
    fclose(f);
    return en;
}

static bool find_eth_iface(char *out, size_t out_len) {
    out[0] = '\0';
    DIR *d = opendir("/sys/class/net");
    if (!d) return false;
    struct dirent *de;
    bool ok = false;
    while ((de = readdir(d)) != NULL) {
        if (strncmp(de->d_name, "eth", 3) == 0 || strncmp(de->d_name, "usb", 3) == 0) {
            snprintf(out, out_len, "%s", de->d_name);
            ok = true;
            break;
        }
    }
    closedir(d);
    return ok;
}

static bool iface_carrier_up(const char *iface) {
    char p[96], b[16];
    snprintf(p, sizeof(p), "/sys/class/net/%s/carrier", iface);
    return read_line(p, b, sizeof(b)) && b[0] == '1';
}

static const char *net_mgr_path(void) {
    if (access(NET_MGR_SCRIPT_1, X_OK) == 0) return NET_MGR_SCRIPT_1;
    if (access(NET_MGR_SCRIPT_2, X_OK) == 0) return NET_MGR_SCRIPT_2;
    return NULL;
}



static void net_tick(int *eth_down_polls, time_t *last_conf_mtime, bool *eth_enabled) {
    time_t m = file_mtime(ETH_CONF_FILE);
    if (m != *last_conf_mtime) {
        *last_conf_mtime = m;
        *eth_enabled = eth_enabled_conf();
        g_net_kick = 1;
    }

    const char *nm = net_mgr_path();
    if (!nm) return;

    char state[128] = "";
    read_line(NET_STATE_FILE, state, sizeof(state));
    char eth_if[32] = "";
    bool has_eth = *eth_enabled && find_eth_iface(eth_if, sizeof(eth_if));
    bool eth_state = strstr(state, ":ethernet:") != NULL;
    bool trial_active = file_exists(NET_TRIAL_FILE);

    bool need_action = false;
    if (g_net_kick || trial_active) {
        g_net_kick = 0;
        need_action = true;
    } else if (has_eth) {
        if (iface_carrier_up(eth_if)) {
            *eth_down_polls = 0;
            if (!eth_state || strncmp(state, eth_if, strlen(eth_if)) != 0) {
                need_action = true;
            } else if (find_proc("wpa_supplicant", NULL) < 0 && file_exists(WPA_CONF_FILE)) {
                need_action = true;
            }
        } else {
            (*eth_down_polls)++;
            if (eth_state && *eth_down_polls >= 2) {
                need_action = true;
            } else if (!eth_state && find_proc("wpa_supplicant", NULL) < 0 && file_exists(WPA_CONF_FILE)) {
                need_action = true;
            }
        }
    } else {
        *eth_down_polls = 0;
        if (eth_state) {
            need_action = true;
        } else if (find_proc("wpa_supplicant", NULL) < 0 && file_exists(WPA_CONF_FILE)) {
            need_action = true;
        }
    }

    if (need_action) {
        sup_log("Network state change detected, running network_manager.sh check_once");
        (void)run_short("/bin/sh", nm, "check_once", NET_LOG_PATH);
    }
}

static void write_pid_file(void) {
    FILE *f = fopen(SUP_PID_FILE, "w");
    if (!f) return;
    fprintf(f, "%d\n", (int)getpid());
    fclose(f);
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--no-watchdog") == 0) g_no_watchdog = true;
    }

    bool is_pid1 = (getpid() == 1);
    /* Single-instance lock so init.sh can never start a second hub_sup alongside PID 1 */
    int lock_fd = open("/var/run/hub_sup.lock", O_CREAT | O_RDWR | O_CLOEXEC, 0644);
    if (lock_fd >= 0 && flock(lock_fd, LOCK_EX | LOCK_NB) < 0 && !is_pid1) {
        close(lock_fd);
        return 0;
    }
    signal(SIGTERM, is_pid1 ? SIG_IGN : on_term);
    signal(SIGINT, is_pid1 ? SIG_IGN : on_term);
    signal(SIGUSR1, on_usr1);
    signal(SIGPIPE, SIG_IGN);

    write_pid_file();
    wd_open();
    sup_log("hub_sup started");

    svc_t daemon_svc = { "hub_daemon", DAEMON_BIN, "8089", NULL, NULL, NULL, -1, 0, 0, 5 };
    svc_t rf_svc     = { "hub_rf",     RF_BIN,     NULL,   NULL, NULL, NULL, -1, 0, 0, 5 };
    svc_t bt_svc     = { "hub_btstack", BT_BIN,    NULL,   NULL, NULL, NULL, -1, 0, 0, 5 };

    time_t last_bt_mtime = file_mtime(BT_ADAPTERS_FILE);
    time_t last_conf_mtime = 0;
    bool eth_enabled = eth_enabled_conf();
    int eth_down_polls = 0;
    int tick_n = 0;

    while (!g_stop) {
        reap_children();
        if (g_wd_fd < 0) wd_open();
        wd_pet();

        if (file_exists(STOP_FLAG)) {
            if (!is_pid1) {
                sup_log("stop flag seen, exiting cleanly");
                break;
            }
            /* PID 1 must never exit; keep reaping zombies and petting watchdog */
            for (int i = 0; i < 6; i++) {
                struct timespec req = { .tv_sec = 0, .tv_nsec = 500000000L };
                nanosleep(&req, NULL);
            }
            continue;
        }

        time_t now = mono_s();

        /* 1. Core daemons */
        svc_tick(&daemon_svc, now, true);
        svc_tick(&rf_svc, now, true);

        /* 2. BTstack (respect bt_disabled.conf and transient lock) */
        bool bt_disabled = file_exists(BT_DISABLED_FILE);
        struct stat lst;
        bool bt_locked = false;
        if (stat(BT_LOCK_FILE, &lst) == 0) {
            if (time(NULL) - lst.st_mtime > 120) {
                unlink(BT_LOCK_FILE);
            } else {
                bt_locked = true;
            }
        }
        time_t bt_m = file_mtime(BT_ADAPTERS_FILE);
        if (bt_m != last_bt_mtime) {
            last_bt_mtime = bt_m;
            if (!bt_disabled && !bt_locked) {
                sup_log("bt_adapters.json changed, restarting hub_btstack");
                kill_proc_name("hub_btstack", SIGTERM);
                usleep(300000);
                kill_proc_name("hub_btstack", SIGKILL);
                bt_svc.pid = -1;
                bt_svc.started_at = 0;
            }
        }
        if (!bt_locked) {
            svc_tick(&bt_svc, now, !bt_disabled);
        }

        /* 3. Lightweight network watch (invokes shell only on link transitions) */
        net_tick(&eth_down_polls, &last_conf_mtime, &eth_enabled);

        /* 4. Periodic log capping every ~21 s (7 * 3 s) */
        tick_n = (tick_n + 1) % 7;
        if (tick_n == 0) {
            size_t cap = configured_log_cap();
            cap_log(SUP_LOG_PATH, cap);
            cap_log(NET_LOG_PATH, cap);
            cap_log(BT_LOG_PATH, cap);
        }

        /* Sleep 3 s in short chunks so SIGTERM/SIGUSR1 responds promptly */
        for (int i = 0; i < 6 && !g_stop && !g_net_kick; i++) {
            struct timespec req = { .tv_sec = 0, .tv_nsec = 500000000L };
            nanosleep(&req, NULL);
        }
    }

    if (file_exists(STOP_FLAG)) {
        wd_close_magic();
    } else if (g_wd_fd >= 0) {
        wd_close_magic();
    }
    sup_log("hub_sup exited");
    return 0;
}
