/* Included by remote_blob.c so the worker shares its serialised sender. */
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/klog.h>
#include "remote_input.h"

static pthread_mutex_t diag_lock = PTHREAD_MUTEX_INITIALIZER;
static uint32_t diag_id, diag_last;
static uint8_t diag_source;
static size_t diag_limit;
static bool diag_cancelled;

bool remote_diag_busy(void) {
    pthread_mutex_lock(&diag_lock);
    bool busy = diag_id != 0;
    pthread_mutex_unlock(&diag_lock);
    return busy;
}

static bool diag_yield(void) {
    uint64_t until = get_monotonic_ms() + 10000;
    do {
        pthread_mutex_lock(&diag_lock);
        bool stop = diag_cancelled;
        pthread_mutex_unlock(&diag_lock);
        if (stop || !g_running || g_is_ota_updating || g_is_syncing_config) return false;
        if (!remote_held_key_info(NULL,NULL,NULL) && !g_is_switching_activity) return true;
        usleep(50000);
    } while (get_monotonic_ms() < until);
    return false;
}

static ssize_t diag_tail(unsigned source, char *buf, size_t cap) {
    static const char *paths[] = {"/data/remote_flightlog.txt", "/tmp/remote_ui.log", "/data/crash.log"};
    if (source == 3) return klogctl(3, buf, cap); /* READ_ALL, never clear */
    if (source >= sizeof(paths)/sizeof(paths[0])) return -1;
    int fd = open(paths[source], O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    if (fd < 0) return -1;
    struct stat st;
    ssize_t n = -1;
    if (!fstat(fd,&st) && S_ISREG(st.st_mode))
        n = pread(fd,buf,cap,st.st_size > (off_t)cap ? st.st_size-(off_t)cap : 0);
    close(fd);
    return n;
}

static void *diag_worker(void *unused) {
    (void)unused;
    char *buf = malloc(diag_limit);
    if (buf && diag_yield()) {
        ssize_t n = diag_tail(diag_source, buf, diag_limit);
        if (n <= 0) n = snprintf(buf,diag_limit,"No records available for this source.\n");
        remote_blob_send(RF_BLOB_KIND_DIAG_LOG,RF_BLOB_FMT_RAW,(uint8_t *)buf,n,NULL);
    }
    free(buf);
    pthread_mutex_lock(&diag_lock);
    diag_id = 0;
    pthread_mutex_unlock(&diag_lock);
    return NULL;
}

void remote_diag_request(const uint8_t *p) {
    uint32_t id = 0;
    for (int i=0;i<4;i++) id |= (uint32_t)p[i+2] << (8*i);
    if (!id) return;
    pthread_mutex_lock(&diag_lock);
    if (!p[0]) {
        if (id == diag_id) diag_cancelled = true;
    } else if (!diag_id && id != diag_last && p[0]<=64 && p[1]<=3) {
        diag_id = id;
        diag_cancelled = false;
        diag_limit = p[0]*1024u;
        diag_source = p[1];
        pthread_t thread;
        if (pthread_create(&thread,NULL,diag_worker,NULL)) diag_id = 0;
        else {
            diag_last = id;
            pthread_detach(thread);
        }
    }
    pthread_mutex_unlock(&diag_lock);
}
