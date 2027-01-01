/* The radio chip's firmware (CC2544), changed by the remote itself: remote_radio.h */
#include "remote_radio.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "cc2544_fast_v72.h"
#include "remote_fb.h"
#include "remote_i18n.h"
#include "remote_power.h"
#include "remote_present.h"
#include "remote_rf.h"
#include "remote_state.h"
#include "remote_ui.h"
#include "sha256.h"

#define RADIO_PROG_DEV "/dev/rffw"
#define RADIO_TRIES 3

bool remote_radio_patch(uint8_t *fw, bool fast) {
    const size_t hooks = sizeof(cc2544_hooks) / sizeof(cc2544_hooks[0]);
    /* Back to stock first, also from another version of the loop; the checksum proves the result */
    memset(fw + CC2544_FW_END, 0xff, CC2544_FW_SIZE - CC2544_FW_END);
    for (size_t i = 0; i < hooks; i++) memcpy(fw + cc2544_hooks[i].addr, cc2544_hooks[i].stock, 3);
    uint8_t version[3], sum[32];
    for (int i = 0; i < 3; i++) {
        version[i] = fw[cc2544_version_bytes[i]];
        fw[cc2544_version_bytes[i]] = 0;
    }
    sha256_hash(fw, CC2544_FW_END, sum);
    for (int i = 0; i < 3; i++) fw[cc2544_version_bytes[i]] = version[i];
    if (memcmp(sum, cc2544_stock_sha256, sizeof(sum)) != 0) return false;
    if (fast) {
        memcpy(fw + CC2544_CODE_ORG, cc2544_code, sizeof(cc2544_code));
        for (size_t i = 0; i < hooks; i++) memcpy(fw + cc2544_hooks[i].addr, cc2544_hooks[i].fast, 3);
    }
    return true;
}

static bool is_fast(const uint8_t *fw) { return memcmp(fw + cc2544_hooks[0].addr, cc2544_hooks[0].stock, 3) != 0; }

static bool read_image(const char *path, uint8_t *fw) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    size_t n = 0;
    ssize_t r;
    while (n < CC2544_FW_SIZE && (r = read(fd, fw + n, CC2544_FW_SIZE - n)) > 0) n += (size_t)r;
    close(fd);
    return n == CC2544_FW_SIZE;
}

static void sync_data_dir(void) {
    int fd = open("/data", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return;
    fsync(fd);
    close(fd);
}

static bool save_pending(const uint8_t *fw) {
    static const char tmp[] = RADIO_PENDING_FILE ".new";
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) return false;
    bool ok = write(fd, fw, CC2544_FW_SIZE) == CC2544_FW_SIZE && fsync(fd) == 0;
    close(fd);
    if (!ok || rename(tmp, RADIO_PENDING_FILE) != 0) {
        unlink(tmp);
        return false;
    }
    sync_data_dir();
    return true;
}

static bool write_chip(const uint8_t *fw, uint8_t *check) {
    for (int i = 1; i <= RADIO_TRIES; i++) {
        int fd = rf_open_device(RADIO_PROG_DEV, 20);
        if (fd < 0) return false;
        ssize_t n = write(fd, fw, CC2544_FW_SIZE); /* the driver reads every page back */
        int err = errno;
        close(fd);
        if (n == CC2544_FW_SIZE && read_image(RADIO_PROG_DEV, check) && memcmp(check, fw, CC2544_FW_SIZE) == 0) return true;
        printf("[-] Radio firmware: try %d failed: %s\n", i, n < 0 ? strerror(err) : "read back differs");
    }
    return false;
}

static void draw_progress(void) {
    if (!g_fb_mem || !g_screen_on) return;
    fb_fill_rect(0, 0, FB_WIDTH, FB_HEIGHT, RGB_BG);
    ui_status_title(tr(STR_RADIO_SPEED));
    ui_label(10, 110, 220, 44, tr(STR_RADIO_WRITING), &g_font_title, RGB_WHITE, true);
    ui_label(10, 160, 220, 32, tr(STR_RADIO_ABOUT_A_MINUTE), g_theme.font_main_base, RGB_TEXT_MUTED, true);
    ui_label(10, 192, 220, 32, tr(STR_RADIO_KEEP_BATTERY), g_theme.font_main_base, RGB_YELLOW, true);
    fb_present(g_backbuffer, false);
}

static volatile bool s_feeding;
static void *feed_watchdog(void *arg) {
    while (s_feeding) {
        remote_wdt_ping();
        usleep(500000);
    }
    return arg;
}

/* With the programmer loaded. The source is what a cut left or else the chip. */
static remote_str_id_t change_firmware(int want, uint8_t *fw, uint8_t *check) {
    bool pending = read_image(RADIO_PENDING_FILE, fw);
    bool fast = want >= 0 ? want == 1 : pending && is_fast(fw);
    if (pending && !remote_radio_patch(fw, fast)) pending = false;
    if (!pending) {
        if (want < 0) { /* not a firmware: nothing to repair with */
            unlink(RADIO_PENDING_FILE);
            return STR_RADIO_FAILED;
        }
        int fd = rf_open_device(RADIO_PROG_DEV, 20); /* waits for the device node */
        if (fd >= 0) close(fd);
        if (fd < 0 || !read_image(RADIO_PROG_DEV, fw)) return STR_RADIO_FAILED;
        if (!remote_radio_patch(fw, fast)) return STR_RADIO_UNKNOWN;
    }
    if (!save_pending(fw)) return STR_RADIO_FAILED; /* never a write that a cut could not repair */
    if (!write_chip(fw, check)) return STR_RADIO_FAILED;
    if (fast) {
        int fd = open(RADIO_FAST_FILE, O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
        if (fd >= 0) close(fd);
    } else {
        unlink(RADIO_FAST_FILE);
    }
    unlink(RADIO_PENDING_FILE);
    sync_data_dir();
    return STR_RADIO_DONE;
}

void remote_radio_run(int want) {
    if ((want < 0 && access(RADIO_PENDING_FILE, F_OK) != 0) || !remote_radio_supported()) return;
    printf("[*] Radio firmware: %s\n", want < 0 ? "finishing a write that was cut" : want ? "fast" : "stock");
    draw_progress();
    remote_wdt_init();
    pthread_t feeder;
    s_feeding = true;
    bool feeding = pthread_create(&feeder, NULL, feed_watchdog, NULL) == 0;
    remote_str_id_t result = STR_RADIO_FAILED;
    uint8_t *fw = malloc(2 * CC2544_FW_SIZE);
    /* Without the feeder the watchdog would cut the write */
    if (feeding && fw) {
        if (system("rmmod harmony_cc2544; modprobe harmony_cc2544_prog") == 0)
            result = change_firmware(want, fw, fw + CC2544_FW_SIZE);
        if (system("rmmod harmony_cc2544_prog; modprobe harmony_cc2544") != 0)
            printf("[-] The radio's driver did not load again\n");
    }
    free(fw);
    s_feeding = false;
    if (feeding) pthread_join(feeder, NULL);
    printf("[*] Radio firmware: %s\n", tr_lang(result, REMOTE_LANG_EN));
    show_notice(tr(result), 6000);
}
