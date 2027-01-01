/* The firmware of the CC2544 radio chip, changed by the device itself: cc2544_fw.h */
#include "cc2544_fw.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include "sha256.h"

#ifdef CC2544_FW_TEST /* tests/test_cc2544_fw.c: a file is the chip */
extern char cc2544_test_chip[];
#define PROG_DEV cc2544_test_chip
#define PROG_MODULE "/"
#define PROG_LOAD "true"
#define PROG_UNLOAD "true"
#else
#define PROG_DEV "/dev/rffw"
#define PROG_MODULE "/sys/module/harmony_cc2544_prog"
#define PROG_LOAD "rmmod harmony_cc2544 2>/dev/null; [ -d " PROG_MODULE " ] || " \
                  "insmod /lib/modules/$(uname -r)/updates/harmony_cc2544_prog.ko"
#define PROG_UNLOAD "rmmod harmony_cc2544_prog; modprobe harmony_cc2544"
#endif
#define WRITE_TRIES 3

/* Back to stock, also from another version of the code; the checksum proves the result. Else the hooks
 * are as before. */
static bool to_stock(const cc2544_change_t *change, uint8_t *fw, bool *was_fast) {
    uint8_t hooks[8][3], version[3], sum[32];
    memset(fw + change->end, 0xff, CC2544_FW_SIZE - change->end);
    for (int i = 0; i < change->hook_count; i++) {
        memcpy(hooks[i], fw + change->hooks[i].addr, 3);
        memcpy(fw + change->hooks[i].addr, change->hooks[i].stock, 3);
    }
    for (int i = 0; i < 3; i++) {
        uint16_t at = change->version_bytes[i];
        version[i] = fw[at];
        if (at) fw[at] = 0;
    }
    sha256_hash(fw, change->end, sum);
    for (int i = 0; i < 3; i++) fw[change->version_bytes[i]] = version[i];
    *was_fast = memcmp(hooks[0], change->hooks[0].stock, 3) != 0;
    if (memcmp(sum, change->sha256, sizeof(sum)) == 0) return true;
    for (int i = 0; i < change->hook_count; i++) memcpy(fw + change->hooks[i].addr, hooks[i], 3);
    return false;
}

bool cc2544_fw_patch(const cc2544_change_t *change, uint8_t *fw, int want, bool *fast) {
    bool was_fast = false;
    while (change && !to_stock(change, fw, &was_fast)) change = change->next; /* all end at the same address */
    if (!change) return false;
    *fast = want < 0 ? was_fast : want == 1;
    if (*fast) {
        memcpy(fw + change->org, change->code, change->code_size);
        for (int i = 0; i < change->hook_count; i++) memcpy(fw + change->hooks[i].addr, change->hooks[i].fast, 3);
    }
    return true;
}

static bool read_image(const char *path, uint8_t *fw) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    size_t n = 0;
    ssize_t r;
    while (n < CC2544_FW_SIZE && (r = read(fd, fw + n, CC2544_FW_SIZE - n)) > 0) n += (size_t)r;
    close(fd);
    return n == CC2544_FW_SIZE;
}

static void sync_dir_of(const char *path) {
    char dir[PATH_MAX];
    snprintf(dir, sizeof(dir), "%s", path);
    char *slash = strrchr(dir, '/');
    if (!slash) return;
    *slash = '\0';
    int fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return;
    fsync(fd);
    close(fd);
}

static bool save_pending(const char *path, const uint8_t *fw) {
    char tmp[PATH_MAX];
    snprintf(tmp, sizeof(tmp), "%s.new", path);
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) return false;
    bool ok = write(fd, fw, CC2544_FW_SIZE) == CC2544_FW_SIZE && fsync(fd) == 0;
    close(fd);
    if (!ok || rename(tmp, path) != 0) {
        unlink(tmp);
        return false;
    }
    sync_dir_of(path);
    return true;
}

static bool write_chip(const uint8_t *fw, uint8_t *check) {
    for (int i = 1; i <= WRITE_TRIES; i++) {
        int fd = open(PROG_DEV, O_RDWR | O_CLOEXEC);
        if (fd < 0) return false;
        ssize_t n = write(fd, fw, CC2544_FW_SIZE); /* the driver reads every page back */
        int err = errno;
        close(fd);
        if (n == CC2544_FW_SIZE && read_image(PROG_DEV, check) && memcmp(check, fw, CC2544_FW_SIZE) == 0) return true;
        printf("[-] Radio firmware: try %d failed: %s\n", i, n < 0 ? strerror(err) : "read back differs");
    }
    return false;
}

/* With the programmer loaded. A cut write leaves its choice in pending. The source is the chip when it
 * holds a known firmware: page 0 is erased first and written last, so then it holds all of it, and a
 * pending file from another Hub (a backup) cannot bring that model's radio tuning. Else the bytes of
 * pending. */
static cc2544_fw_result_t change_chip(const cc2544_change_t *change, const char *pending, int want, bool *fast,
                                      uint8_t *fw, uint8_t *check) {
    if (want < 0) {
        if (!read_image(pending, check) || !cc2544_fw_patch(change, check, -1, fast)) {
            unlink(pending); /* not a firmware: nothing to repair with */
            return CC2544_FW_FAILED;
        }
        want = *fast;
    }
    bool read = false, known = false;
    for (int i = 0; i < 2 && !known; i++) { /* read again before one wrong bit says "unknown" */
        bool ok = read_image(PROG_DEV, fw);
        read |= ok;
        known = ok && cc2544_fw_patch(change, fw, want, fast);
    }
    if (!known && !(read_image(pending, fw) && cc2544_fw_patch(change, fw, want, fast)))
        return read ? CC2544_FW_UNKNOWN : CC2544_FW_FAILED;
    if (!save_pending(pending, fw)) return CC2544_FW_FAILED; /* never a write that a cut could not repair */
    return write_chip(fw, check) ? CC2544_FW_DONE : CC2544_FW_FAILED;
}

bool cc2544_fw_due(const char *pending, int want) {
    return cc2544_fw_supported() && (want >= 0 || access(pending, F_OK) == 0 || access(PROG_MODULE, F_OK) == 0);
}

cc2544_fw_result_t cc2544_fw_change(const cc2544_change_t *change, const char *pending, int want, bool *fast) {
    cc2544_fw_result_t result = CC2544_FW_FAILED;
    *fast = false;
    if (want < 0 && access(pending, F_OK) != 0) {
        result = CC2544_FW_NONE;
    } else {
        printf("[*] Radio firmware: %s\n", want < 0 ? "finishing a write that was cut" : want ? "fast" : "stock");
        fflush(stdout);
        uint8_t *fw = malloc(2 * CC2544_FW_SIZE);
        if (fw && system(PROG_LOAD) == 0) {
            for (int i = 0; i < 20 && access(PROG_DEV, F_OK) != 0; i++) usleep(100000);
            result = change_chip(change, pending, want, fast, fw, fw + CC2544_FW_SIZE);
        }
        free(fw);
    }
    if (system(PROG_UNLOAD) != 0)
        printf("[-] The radio's driver did not load again\n");
    if (result == CC2544_FW_DONE) {
        unlink(pending);
        sync_dir_of(pending);
    }
    static const char *const names[] = { "driver loaded again", "changed", "failed", "not a known stock firmware" };
    printf("[*] Radio firmware: %s\n", names[result]);
    fflush(stdout);
    return result;
}
