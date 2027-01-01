#define _GNU_SOURCE
#include "media_cover.h"

#if HARMONY_NOW_PLAYING_V2

#include "device_state.h"
#include "harmony_limits.h"
#include "http_util.h"

#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define MAX_COVER_SLOTS       32
#define MAX_COVER_IN_FLIGHT   2
#define MAX_COVER_KEEP        (MAX_IR_DEVICES + 1)
#define MAX_COVER_CACHE_TRACK (MAX_IR_DEVICES + 32)
#define COVER_RETRY_MS        60000LL
#define COVER_FETCH_TIMEOUT_S 5
#define COVER_MAX_BYTES       (512 * 1024)
#define COVER_CA_BUNDLE       "/data/harmony/cacert.pem"

typedef struct {
    char hash[MEDIA_COVER_HASH_LEN + 1];
    long long used_ms;
} cache_entry_t;

typedef struct {
    char device[64];
    char url[DS_COVER_URL_MAX + 1];
    char done_hash[MEDIA_COVER_HASH_LEN + 1];
    int in_flight;
    int failed;
    long long fail_ms;
    long long last_used_ms;
} cover_slot_t;

typedef struct {
    char device[64];
    char url[DS_COVER_URL_MAX + 1];
    char cache_dir[256];
    char helper_bin[256];
} fetch_job_t;

static pthread_mutex_t g_cov_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_helper_lock = PTHREAD_MUTEX_INITIALIZER; /* 1 hub_cover at a time */
static cover_slot_t *g_slots[MAX_COVER_SLOTS];
static cache_entry_t g_cache[MAX_COVER_CACHE_TRACK];
static int g_in_flight_total;
static char g_cache_dir[256] = MEDIA_COVER_CACHE_DIR_DEFAULT;
static int g_cache_dir_explicit;
static int g_cache_cleaned;
static char g_helper_bin[256] = MEDIA_COVER_HELPER_BIN_DEFAULT;
static int g_helper_bin_explicit;
static char g_meminfo_path[256] = "/proc/meminfo";
static int g_cached_limit;

static long long cov_mono_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000LL + (long long)(ts.tv_nsec / 1000000L);
}

int media_cover_is_valid_hash(const char *hash) {
    if (!hash || strlen(hash) != MEDIA_COVER_HASH_LEN) return 0;
    for (int i = 0; i < MEDIA_COVER_HASH_LEN; i++) {
        char c = hash[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return 0;
    }
    return 1;
}

static const char *effective_cache_dir_locked(void) {
#ifdef TEST_HARNESS
    if (!g_cache_dir_explicit) {
        const char *env = getenv("HARMONY_TEST_MEDIA_COVER_DIR");
        if (env && env[0]) return env;
    }
#endif
    return g_cache_dir;
}

static const char *effective_helper_bin_locked(void) {
#ifdef TEST_HARNESS
    if (!g_helper_bin_explicit) {
        const char *env = getenv("HARMONY_HUB_COVER");
        if (env && env[0]) return env;
    }
#endif
    return g_helper_bin;
}

void media_cover_set_cache_dir(const char *dir) {
    pthread_mutex_lock(&g_cov_lock);
    snprintf(g_cache_dir, sizeof(g_cache_dir), "%s", (dir && dir[0]) ? dir : MEDIA_COVER_CACHE_DIR_DEFAULT);
    g_cache_dir_explicit = (dir && dir[0]) ? 1 : 0;
    g_cache_cleaned = 0;
    pthread_mutex_unlock(&g_cov_lock);
}

void media_cover_set_helper_path(const char *path) {
    pthread_mutex_lock(&g_cov_lock);
    snprintf(g_helper_bin, sizeof(g_helper_bin), "%s", (path && path[0]) ? path : MEDIA_COVER_HELPER_BIN_DEFAULT);
    g_helper_bin_explicit = (path && path[0]) ? 1 : 0;
    pthread_mutex_unlock(&g_cov_lock);
}

void media_cover_set_meminfo_path(const char *path) {
    pthread_mutex_lock(&g_cov_lock);
    snprintf(g_meminfo_path, sizeof(g_meminfo_path), "%s", (path && path[0]) ? path : "/proc/meminfo");
    g_cached_limit = 0;
    pthread_mutex_unlock(&g_cov_lock);
}

int media_cover_parse_url(const char *url, mc_url_t *out) {
    if (!url || !out) return -1;
    memset(out, 0, sizeof(*out));
    size_t len = strlen(url);
    if (len == 0 || len > DS_COVER_URL_MAX) return -1;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)url[i];
        if (c <= 0x20 || c == 0x7f) return -1;
    }
    const char *p = NULL;
    if (strncasecmp(url, "https://", 8) == 0) {
        out->tls = 1;
        out->port = 443;
        p = url + 8;
    } else if (strncasecmp(url, "http://", 7) == 0) {
        out->tls = 0;
        out->port = 80;
        p = url + 7;
    } else {
        return -1;
    }

    const char *auth_end = p;
    while (*auth_end && *auth_end != '/' && *auth_end != '?' && *auth_end != '#') auth_end++;
    if (auth_end == p) return -1;
    /* Reject userinfo (@) in authority for cover URLs. */
    for (const char *s = p; s < auth_end; s++) {
        if (*s == '@') return -1;
    }

    const char *host_start = p;
    const char *host_end = auth_end;
    if (*p == '[') {
        const char *rb = memchr(p + 1, ']', (size_t)(auth_end - (p + 1)));
        if (!rb || rb == p + 1) return -1;
        host_start = p + 1;
        host_end = rb;
        if (rb + 1 < auth_end) {
            if (rb[1] != ':') return -1;
            const char *pp = rb + 2;
            if (pp == auth_end) return -1;
            long port = 0;
            for (; pp < auth_end; pp++) {
                if (*pp < '0' || *pp > '9') return -1;
                port = port * 10 + (*pp - '0');
                if (port > 65535) return -1;
            }
            if (port < 1) return -1;
            out->port = (int)port;
        }
    } else {
        const char *colon = memchr(p, ':', (size_t)(auth_end - p));
        if (colon) {
            host_end = colon;
            const char *pp = colon + 1;
            if (pp == auth_end) return -1;
            long port = 0;
            for (; pp < auth_end; pp++) {
                if (*pp < '0' || *pp > '9') return -1;
                port = port * 10 + (*pp - '0');
                if (port > 65535) return -1;
            }
            if (port < 1) return -1;
            out->port = (int)port;
        }
    }
    size_t hlen = (size_t)(host_end - host_start);
    if (hlen == 0 || hlen >= sizeof(out->host)) return -1;
    memcpy(out->host, host_start, hlen);
    out->host[hlen] = '\0';
    return 0;
}

static int ipv4_is_local(uint32_t host_order) {
    return (host_order >> 24) == 127u || host_order == 0u;
}

static int ipv4_is_private(uint32_t a) {
    if ((a & 0xFF000000u) == 0x0A000000u) return 1; /* 10.0.0.0/8 */
    if ((a & 0xFFF00000u) == 0xAC100000u) return 1; /* 172.16.0.0/12 */
    if ((a & 0xFFFF0000u) == 0xC0A80000u) return 1; /* 192.168.0.0/16 */
    if ((a & 0xFFFF0000u) == 0xA9FE0000u) return 1; /* 169.254.0.0/16 */
    return 0;
}

static int addr_is_local(const struct addrinfo *ai) {
    if (ai->ai_family == AF_INET) {
        uint32_t a = ntohl(((const struct sockaddr_in *)ai->ai_addr)->sin_addr.s_addr);
        return ipv4_is_local(a);
    }
    if (ai->ai_family == AF_INET6) {
        const struct in6_addr *a6 = &((const struct sockaddr_in6 *)ai->ai_addr)->sin6_addr;
        if (IN6_IS_ADDR_LOOPBACK(a6) || IN6_IS_ADDR_UNSPECIFIED(a6)) return 1;
        if (IN6_IS_ADDR_V4MAPPED(a6)) {
            uint32_t v4 = ((uint32_t)a6->s6_addr[12] << 24) | ((uint32_t)a6->s6_addr[13] << 16) |
                          ((uint32_t)a6->s6_addr[14] << 8) | (uint32_t)a6->s6_addr[15];
            return ipv4_is_local(v4);
        }
    }
    return 0;
}

static int addr_is_private(const struct addrinfo *ai) {
    if (ai->ai_family == AF_INET) {
        uint32_t a = ntohl(((const struct sockaddr_in *)ai->ai_addr)->sin_addr.s_addr);
        return ipv4_is_private(a);
    }
    if (ai->ai_family == AF_INET6) {
        const struct in6_addr *a6 = &((const struct sockaddr_in6 *)ai->ai_addr)->sin6_addr;
        if ((a6->s6_addr[0] & 0xFEu) == 0xFCu) return 1; /* fc00::/7 ULA */
        if (a6->s6_addr[0] == 0xFEu && (a6->s6_addr[1] & 0xC0u) == 0x80u) return 1; /* fe80::/10 link-local */
        if (IN6_IS_ADDR_V4MAPPED(a6)) {
            uint32_t v4 = ((uint32_t)a6->s6_addr[12] << 24) | ((uint32_t)a6->s6_addr[13] << 16) |
                          ((uint32_t)a6->s6_addr[14] << 8) | (uint32_t)a6->s6_addr[15];
            return ipv4_is_private(v4);
        }
    }
    return 0;
}

#ifdef TEST_HARNESS
static int test_loopback_port_allowed(int port) {
    const char *p = getenv("HARMONY_TEST_MEDIA_COVER_LOOPBACK_PORTS");
    while (p && *p) {
        char *end = NULL;
        long v = strtol(p, &end, 10);
        if (end == p) { p++; continue; }
        if (v == port) return 1;
        p = end;
    }
    return 0;
}
#else
#define test_loopback_port_allowed(port) ((void)(port), 0)
#endif

int media_cover_resolve_checked(const char *host, int port, char *out_addrs, size_t out_sz,
                                int *all_private) {
    if (!host || !host[0] || !out_addrs || out_sz == 0) return -1;
    out_addrs[0] = '\0';
    if (all_private) *all_private = 0;

    struct addrinfo hints, *res = NULL, *ai;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, NULL, &hints, &res) != 0 || !res) return -1;

    int rc = 0, n = 0;
    int priv = 1;
    size_t len = 0;
    for (ai = res; ai; ai = ai->ai_next) {
        if (ai->ai_family != AF_INET && ai->ai_family != AF_INET6) continue;
        int is_loc = addr_is_local(ai);
        if (is_loc && !test_loopback_port_allowed(port)) {
            rc = -2;
            break;
        }
        if (!is_loc && !addr_is_private(ai)) priv = 0;
        if (n >= 4) continue; /* still inspect every address */
        char num[64];
        if (getnameinfo(ai->ai_addr, ai->ai_addrlen, num, sizeof(num), NULL, 0, NI_NUMERICHOST) != 0) {
            continue;
        }
        int w = snprintf(out_addrs + len, out_sz - len, "%s%s", len ? "," : "", num);
        if (w < 0 || (size_t)w >= out_sz - len) {
            out_addrs[len] = '\0';
            continue;
        }
        len += (size_t)w;
        n++;
    }
    freeaddrinfo(res);
    if (rc == 0 && n == 0) return -1;
    if (rc == 0 && all_private) *all_private = priv;
    return rc;
}

int media_cover_cache_limit_from_meminfo(const char *meminfo_path) {
    FILE *f = fopen(meminfo_path ? meminfo_path : "/proc/meminfo", "r");
    if (!f) return 4;
    char line[128];
    long kb = 0;
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "MemTotal:", 9) == 0) {
            if (sscanf(line + 9, "%ld", &kb) == 1) break;
        }
    }
    fclose(f);
    if (kb > 48L * 1024L) return 8;
    return 4;
}

static void cache_touch_locked(const char *hash, long long now) {
    int free_i = -1;
    int old_i = 0;
    for (int i = 0; i < MAX_COVER_CACHE_TRACK; i++) {
        if (g_cache[i].hash[0] && strcmp(g_cache[i].hash, hash) == 0) {
            g_cache[i].used_ms = now;
            return;
        }
        if (!g_cache[i].hash[0] && free_i < 0) free_i = i;
        if (g_cache[i].used_ms < g_cache[old_i].used_ms) old_i = i;
    }
    int idx = free_i >= 0 ? free_i : old_i;
    snprintf(g_cache[idx].hash, sizeof(g_cache[idx].hash), "%s", hash);
    g_cache[idx].used_ms = now;
}

int media_cover_open_path(const char *hash, char *out_path, size_t out_sz) {
    if (!media_cover_is_valid_hash(hash) || !out_path || out_sz == 0) return -1;
    char dir[256];
    pthread_mutex_lock(&g_cov_lock);
    snprintf(dir, sizeof(dir), "%s", effective_cache_dir_locked());
    pthread_mutex_unlock(&g_cov_lock);

    char p[320];
    int n = snprintf(p, sizeof(p), "%s/%s.png", dir, hash);
    if (n < 0 || (size_t)n >= sizeof(p)) return -1;
    struct stat st;
    if (stat(p, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0) return -1;

    pthread_mutex_lock(&g_cov_lock);
    cache_touch_locked(hash, cov_mono_ms());
    pthread_mutex_unlock(&g_cov_lock);
    snprintf(out_path, out_sz, "%s", p);
    return 0;
}

static int hash_in_list(const char *h, const char hashes[][MEDIA_COVER_HASH_LEN + 1], int n) {
    for (int i = 0; i < n; i++) {
        if (strcmp(h, hashes[i]) == 0) return 1;
    }
    return 0;
}

void media_cover_evict_except(const char hashes[][MEDIA_COVER_HASH_LEN + 1], int n_hashes, int limit) {
    if (limit < 0) limit = 0;
    char dir[256];
    char unref_hash[MAX_COVER_CACHE_TRACK][MEDIA_COVER_HASH_LEN + 1];
    long long unref_ts[MAX_COVER_CACHE_TRACK];
    int n_unref = 0;

    pthread_mutex_lock(&g_cov_lock);
    snprintf(dir, sizeof(dir), "%s", effective_cache_dir_locked());
    for (int i = 0; i < MAX_COVER_CACHE_TRACK; i++) {
        if (!g_cache[i].hash[0]) continue;
        if (hash_in_list(g_cache[i].hash, hashes, n_hashes)) continue;
        snprintf(unref_hash[n_unref], sizeof(unref_hash[n_unref]), "%s", g_cache[i].hash);
        unref_ts[n_unref] = g_cache[i].used_ms;
        n_unref++;
    }
    pthread_mutex_unlock(&g_cov_lock);

    while (n_unref > limit) {
        int old_i = 0;
        for (int i = 1; i < n_unref; i++) {
            if (unref_ts[i] < unref_ts[old_i]) old_i = i;
        }
        char p[320];
        snprintf(p, sizeof(p), "%s/%s.png", dir, unref_hash[old_i]);
        unlink(p);

        pthread_mutex_lock(&g_cov_lock);
        for (int i = 0; i < MAX_COVER_CACHE_TRACK; i++) {
            if (strcmp(g_cache[i].hash, unref_hash[old_i]) == 0) {
                g_cache[i].hash[0] = '\0';
                g_cache[i].used_ms = 0;
            }
        }
        pthread_mutex_unlock(&g_cov_lock);

        n_unref--;
        if (old_i != n_unref) {
            memcpy(unref_hash[old_i], unref_hash[n_unref], sizeof(unref_hash[old_i]));
            unref_ts[old_i] = unref_ts[n_unref];
        }
    }
}

static void cleanup_orphan_cache_files(const char *dir) {
    DIR *dp = opendir(dir);
    if (!dp) return;
    struct dirent *ent;
    while ((ent = readdir(dp)) != NULL) {
        size_t len = strlen(ent->d_name);
        if (len != MEDIA_COVER_HASH_LEN + 4) continue;
        if (strcmp(ent->d_name + MEDIA_COVER_HASH_LEN, ".png") != 0) continue;
        char hex[MEDIA_COVER_HASH_LEN + 1];
        memcpy(hex, ent->d_name, MEDIA_COVER_HASH_LEN);
        hex[MEDIA_COVER_HASH_LEN] = '\0';
        if (!media_cover_is_valid_hash(hex)) continue;
        char p[320];
        int n = snprintf(p, sizeof(p), "%s/%s.png", dir, hex);
        if (n > 0 && (size_t)n < sizeof(p)) unlink(p);
    }
    closedir(dp);
}

static int dev_in_list(const char *dev, const char *const *list, int n) {
    if (!list || n <= 0) return 0;
    for (int i = 0; i < n; i++) {
        if (list[i] && strcmp(dev, list[i]) == 0) return 1;
    }
    return 0;
}

static cover_slot_t *find_or_alloc_slot_locked(const char *device, const char *const *watch_devs,
                                               int n_watch_devs, long long now) {
    int free_i = -1;
    int old_unwatched = -1;
    int old_idle = -1;
    for (int i = 0; i < MAX_COVER_SLOTS; i++) {
        if (!g_slots[i]) {
            if (free_i < 0) free_i = i;
            continue;
        }
        if (g_slots[i]->device[0] && strcmp(g_slots[i]->device, device) == 0) {
            g_slots[i]->last_used_ms = now;
            return g_slots[i];
        }
        if (!g_slots[i]->device[0] && free_i < 0) free_i = i;
        if (g_slots[i]->device[0] && !g_slots[i]->in_flight) {
            if (old_idle < 0 || g_slots[i]->last_used_ms < g_slots[old_idle]->last_used_ms) {
                old_idle = i;
            }
            if (!dev_in_list(g_slots[i]->device, watch_devs, n_watch_devs)) {
                if (old_unwatched < 0 ||
                    g_slots[i]->last_used_ms < g_slots[old_unwatched]->last_used_ms) {
                    old_unwatched = i;
                }
            }
        }
    }
    int idx = free_i >= 0 ? free_i : (old_unwatched >= 0 ? old_unwatched : old_idle);
    if (idx < 0) return NULL;
    if (!g_slots[idx]) {
        g_slots[idx] = calloc(1, sizeof(*g_slots[idx]));
        if (!g_slots[idx]) return NULL;
    } else {
        memset(g_slots[idx], 0, sizeof(*g_slots[idx]));
    }
    snprintf(g_slots[idx]->device, sizeof(g_slots[idx]->device), "%s", device);
    g_slots[idx]->last_used_ms = now;
    return g_slots[idx];
}

static int parse_fetch_status(const char *spath) {
    FILE *f = fopen(spath, "r");
    if (!f) return 0;
    char line[128];
    int status = 0;
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "status=", 7) == 0) {
            status = atoi(line + 7);
            break;
        }
    }
    fclose(f);
    return status;
}

static void mark_slot_done(const char *device, const char *url, int ok, const char *hash) {
    long long now = cov_mono_ms();
    pthread_mutex_lock(&g_cov_lock);
    if (g_in_flight_total > 0) g_in_flight_total--;
    cover_slot_t *s = NULL;
    for (int i = 0; i < MAX_COVER_SLOTS; i++) {
        if (g_slots[i] && g_slots[i]->device[0] && strcmp(g_slots[i]->device, device) == 0) {
            s = g_slots[i];
            break;
        }
    }
    if (s) {
        s->in_flight = 0;
        s->last_used_ms = now;
        if (strcmp(s->url, url) == 0) {
            if (ok && hash && hash[0]) {
                snprintf(s->done_hash, sizeof(s->done_hash), "%s", hash);
                s->failed = 0;
                s->fail_ms = 0;
                cache_touch_locked(hash, now);
            } else {
                s->done_hash[0] = '\0';
                s->failed = 1;
                s->fail_ms = now;
            }
        }
    }
    pthread_mutex_unlock(&g_cov_lock);
}

static void *cover_worker(void *arg) {
    fetch_job_t *j = (fetch_job_t *)arg;
    int ok = 0;
    char out_hash[MEDIA_COVER_HASH_LEN + 1] = {0};

    mc_url_t parsed_url;
    if (media_cover_parse_url(j->url, &parsed_url) != 0) {
        fprintf(stderr, "media_cover: device %s: invalid url\n", j->device);
        goto done;
    }
    char addrs[256];
    int all_priv = 0;
    int rr = media_cover_resolve_checked(parsed_url.host, parsed_url.port, addrs, sizeof(addrs), &all_priv);
    if (rr != 0) {
        fprintf(stderr, "media_cover: device %s: host rejected or unresolved (%d)\n", j->device, rr);
        goto done;
    }

    char tmpdir[] = "/tmp/hub_cov.XXXXXX";
    if (!mkdtemp(tmpdir)) {
        fprintf(stderr, "media_cover: device %s: mkdtemp failed\n", j->device);
        goto done;
    }
    char in_path[96], st_path[96], png_tmp[96];
    snprintf(in_path, sizeof(in_path), "%s/in", tmpdir);
    snprintf(st_path, sizeof(st_path), "%s/st", tmpdir);
    snprintf(png_tmp, sizeof(png_tmp), "%s/out.png", tmpdir);

    /* Ensure cache directory exists. */
    (void)mkdir(j->cache_dir, 0755);

    if (!hub_fetch_available()) {
        fprintf(stderr, "media_cover: device %s: hub_fetch unavailable\n", j->device);
        goto cleanup;
    }

    char *fargv[20];
    int a = 0;
    fargv[a++] = (char *)hub_fetch_path();
    fargv[a++] = "-T";
    fargv[a++] = "5";
    fargv[a++] = "--no-redirect";
    fargv[a++] = "--max";
    fargv[a++] = "524288";
    fargv[a++] = "--connect-to";
    fargv[a++] = addrs;
    if (parsed_url.tls) {
        if (all_priv) {
            fargv[a++] = "--insecure";
        } else {
            fargv[a++] = "--ca";
            fargv[a++] = COVER_CA_BUNDLE;
        }
    }
    fargv[a++] = "--status-file";
    fargv[a++] = st_path;
    fargv[a++] = "-o";
    fargv[a++] = in_path;
    fargv[a++] = j->url;
    fargv[a] = NULL;

    /* run_argv_limited routes stderr to /dev/null so hub_fetch never logs the cover URL. */
    int rc = run_argv_limited(fargv, in_path, COVER_MAX_BYTES, (COVER_FETCH_TIMEOUT_S + 2) * 1000u);
    int status = parse_fetch_status(st_path);
    struct stat st;
    if (rc != 0 || status != 200 || stat(in_path, &st) != 0 || st.st_size <= 0 ||
        st.st_size > COVER_MAX_BYTES) {
        fprintf(stderr, "media_cover: device %s: fetch failed (status %d)\n", j->device, status);
        goto cleanup;
    }

    /* Drop stale downloads before launching the single decode helper. */
    char cur_url[DS_COVER_URL_MAX + 1];
    if (device_state_copy_cover_url(j->device, cur_url, sizeof(cur_url)) != 0 ||
        strcmp(cur_url, j->url) != 0) {
        goto cleanup;
    }

    /* Serialize hub_cover across the Hub so two progressive JPEGs never overlap in RAM. */
    pthread_mutex_lock(&g_helper_lock);
    char hbuf[128] = {0};
    char *hargv[] = { j->helper_bin, in_path, png_tmp, NULL };
    int hrc = run_argv_capture(hargv, hbuf, sizeof(hbuf), 12000u);
    pthread_mutex_unlock(&g_helper_lock);

    if (hrc != 0) {
        fprintf(stderr, "media_cover: device %s: decode helper failed (exit %d)\n", j->device, hrc);
        goto cleanup;
    }

    char parsed[32] = {0};
    if (sscanf(hbuf, "%16s", parsed) != 1 || !media_cover_is_valid_hash(parsed)) {
        fprintf(stderr, "media_cover: device %s: invalid helper output\n", j->device);
        goto cleanup;
    }

    /* Re-check URL before moving into cache and notifying device_state. */
    if (device_state_copy_cover_url(j->device, cur_url, sizeof(cur_url)) != 0 ||
        strcmp(cur_url, j->url) != 0) {
        goto cleanup;
    }

    char dst[320];
    snprintf(dst, sizeof(dst), "%s/%s.png", j->cache_dir, parsed);
    if (rename(png_tmp, dst) != 0) {
        /* Cross-device rename fallback (/tmp -> custom dir in tests). */
        int rfd = open(png_tmp, O_RDONLY);
        int wfd = (rfd >= 0) ? open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0644) : -1;
        if (rfd < 0 || wfd < 0) {
            if (rfd >= 0) close(rfd);
            if (wfd >= 0) close(wfd);
            fprintf(stderr, "media_cover: device %s: cache store failed\n", j->device);
            goto cleanup;
        }
        char cp[4096];
        ssize_t n;
        int copy_ok = 1;
        while ((n = read(rfd, cp, sizeof(cp))) > 0) {
            ssize_t off = 0;
            while (off < n) {
                ssize_t w = write(wfd, cp + off, (size_t)(n - off));
                if (w <= 0) { copy_ok = 0; break; }
                off += w;
            }
            if (!copy_ok) break;
        }
        if (n < 0) copy_ok = 0;
        close(rfd);
        if (close(wfd) != 0 || !copy_ok) {
            unlink(dst);
            fprintf(stderr, "media_cover: device %s: cache copy failed\n", j->device);
            goto cleanup;
        }
    }

    /* Track the stored file before updating device_state so a race-dropped file is still evicted. */
    pthread_mutex_lock(&g_cov_lock);
    cache_touch_locked(parsed, cov_mono_ms());
    pthread_mutex_unlock(&g_cov_lock);

    snprintf(out_hash, sizeof(out_hash), "%s", parsed);
    ok = (device_state_set_cover_hash(j->device, j->url, out_hash) == 0);

cleanup:
    unlink(in_path);
    unlink(st_path);
    unlink(png_tmp);
    rmdir(tmpdir);
done:
    mark_slot_done(j->device, j->url, ok, out_hash);
    free(j);
    return NULL;
}

void media_cover_tick(int watch_active, const char *const *watch_devs, int n_watch_devs,
                      const char *hold_hash) {
    long long now = cov_mono_ms();
    char clean_dir[256] = {0};
    int do_clean = 0;

    pthread_mutex_lock(&g_cov_lock);
    if (!g_cache_cleaned) {
        g_cache_cleaned = 1;
        snprintf(clean_dir, sizeof(clean_dir), "%s", effective_cache_dir_locked());
        do_clean = 1;
    }
    pthread_mutex_unlock(&g_cov_lock);
    if (do_clean && clean_dir[0]) {
        cleanup_orphan_cache_files(clean_dir);
    }

    /* Kick off fetches only for watched devices (Section 6). */
    if (watch_active && watch_devs && n_watch_devs > 0) {
        for (int i = 0; i < n_watch_devs; i++) {
            const char *dev = watch_devs[i];
            if (!dev || !dev[0]) continue;
            char url[DS_COVER_URL_MAX + 1];
            if (device_state_copy_cover_url(dev, url, sizeof(url)) != 0 || !url[0]) continue;

            char apply_cached[MEDIA_COVER_HASH_LEN + 1] = {0};
            int start = 0;
            char cdir[256], hbin[256];

            pthread_mutex_lock(&g_cov_lock);
            cover_slot_t *s = find_or_alloc_slot_locked(dev, watch_devs, n_watch_devs, now);
            if (s) {
                if (strcmp(s->url, url) != 0) {
                    snprintf(s->url, sizeof(s->url), "%s", url);
                    s->done_hash[0] = '\0';
                    s->failed = 0;
                    s->fail_ms = 0;
                }
                if (s->done_hash[0]) {
                    snprintf(apply_cached, sizeof(apply_cached), "%s", s->done_hash);
                } else if (!s->in_flight && g_in_flight_total < MAX_COVER_IN_FLIGHT &&
                           (!s->failed || now - s->fail_ms >= COVER_RETRY_MS)) {
                    s->in_flight = 1;
                    g_in_flight_total++;
                    snprintf(cdir, sizeof(cdir), "%s", effective_cache_dir_locked());
                    snprintf(hbin, sizeof(hbin), "%s", effective_helper_bin_locked());
                    start = 1;
                }
            }
            pthread_mutex_unlock(&g_cov_lock);

            if (apply_cached[0]) {
                char existing[320];
                if (media_cover_open_path(apply_cached, existing, sizeof(existing)) == 0) {
                    (void)device_state_set_cover_hash(dev, url, apply_cached);
                    continue;
                }
                /* Cache file was evicted: clear done_hash so it can be re-fetched. */
                pthread_mutex_lock(&g_cov_lock);
                s = find_or_alloc_slot_locked(dev, watch_devs, n_watch_devs, now);
                if (s && strcmp(s->url, url) == 0 && strcmp(s->done_hash, apply_cached) == 0) {
                    s->done_hash[0] = '\0';
                    if (!s->in_flight && g_in_flight_total < MAX_COVER_IN_FLIGHT &&
                        (!s->failed || now - s->fail_ms >= COVER_RETRY_MS)) {
                        s->in_flight = 1;
                        g_in_flight_total++;
                        snprintf(cdir, sizeof(cdir), "%s", effective_cache_dir_locked());
                        snprintf(hbin, sizeof(hbin), "%s", effective_helper_bin_locked());
                        start = 1;
                    }
                }
                pthread_mutex_unlock(&g_cov_lock);
            }
            if (!start) continue;

            fetch_job_t *j = (fetch_job_t *)calloc(1, sizeof(*j));
            if (!j) {
                mark_slot_done(dev, url, 0, NULL);
                continue;
            }
            snprintf(j->device, sizeof(j->device), "%s", dev);
            snprintf(j->url, sizeof(j->url), "%s", url);
            snprintf(j->cache_dir, sizeof(j->cache_dir), "%s", cdir);
            snprintf(j->helper_bin, sizeof(j->helper_bin), "%s", hbin);

            pthread_t th;
            pthread_attr_t attr;
            pthread_attr_init(&attr);
            pthread_attr_setstacksize(&attr, 256 * 1024);
            pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
            if (pthread_create(&th, &attr, cover_worker, j) != 0) {
                pthread_attr_destroy(&attr);
                free(j);
                mark_slot_done(dev, url, 0, NULL);
                continue;
            }
            pthread_attr_destroy(&attr);
        }
    }

    /* Evict unreferenced cached covers beyond the RAM limit (4 on 32 MB, 8 on 64 MB). */
    char keep[MAX_COVER_KEEP][MEDIA_COVER_HASH_LEN + 1];
    int nk = device_state_cover_hashes_in_use(keep, MAX_IR_DEVICES);
    if (hold_hash && media_cover_is_valid_hash(hold_hash) && nk < MAX_COVER_KEEP) {
        snprintf(keep[nk++], sizeof(keep[0]), "%s", hold_hash);
    }
    int limit;
    char mpath[256] = {0};
    pthread_mutex_lock(&g_cov_lock);
    limit = g_cached_limit;
    if (limit <= 0) snprintf(mpath, sizeof(mpath), "%s", g_meminfo_path);
    pthread_mutex_unlock(&g_cov_lock);
    if (limit <= 0) {
        limit = media_cover_cache_limit_from_meminfo(mpath);
        pthread_mutex_lock(&g_cov_lock);
        g_cached_limit = limit;
        pthread_mutex_unlock(&g_cov_lock);
    }
    media_cover_evict_except(keep, nk, limit);
}

#endif /* HARMONY_NOW_PLAYING_V2 */
