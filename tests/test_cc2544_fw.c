/* cc2544_fw_patch() on made-up firmwares: stock to fast and back, the newest code in place of an old
 * one, the next known firmware, and one that is not known. (tools/cc2544 tests it with real dumps.)
 * Then cc2544_fw_change() with a file as the chip (built with -DCC2544_FW_TEST -Wl,--wrap=write):
 * written as the programmer does, cut at a page, and finished at the next start. */
#undef NDEBUG
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "cc2544_fw.h"
#include "sha256.h"

#define END 0x3000
#define ORG 0x3100
#define VERSION_AT 0x0200

static const uint8_t code[] = { 1, 2, 3, 4, 5 };
static uint8_t stock[CC2544_FW_SIZE], other[CC2544_FW_SIZE], fw[CC2544_FW_SIZE], want_fast[CC2544_FW_SIZE];

static void describe(cc2544_change_t *c, const uint8_t *image, uint16_t version_at) {
    static uint8_t head[END];
    *c = (cc2544_change_t){ .end = END, .org = ORG, .code = code, .code_size = sizeof(code),
                            .version_bytes = { version_at }, .hook_count = 2,
                            .hooks = { { 0x0100, { 0 }, { 0x12, 0x31, 0x00 } }, { 0x0180, { 0 }, { 0x02, 0x31, 0x02 } } } };
    for (int i = 0; i < 2; i++) memcpy(c->hooks[i].stock, image + c->hooks[i].addr, 3);
    memcpy(head, image, END);
    if (version_at) head[version_at] = 0;
    sha256_hash(head, END, c->sha256);
}

static bool patch(const cc2544_change_t *c, const uint8_t *from, int want, bool *fast) {
    memcpy(fw, from, sizeof(fw));
    return cc2544_fw_patch(c, fw, want, fast);
}

static void check(const cc2544_change_t *known, const cc2544_change_t *own, const uint8_t *image) {
    bool fast;
    memcpy(want_fast, image, sizeof(want_fast));
    memcpy(want_fast + ORG, code, sizeof(code));
    for (int i = 0; i < 2; i++) memcpy(want_fast + own->hooks[i].addr, own->hooks[i].fast, 3);

    assert(patch(known, image, 1, &fast) && fast && !memcmp(fw, want_fast, sizeof(fw)));
    assert(patch(known, want_fast, 1, &fast) && fast && !memcmp(fw, want_fast, sizeof(fw)));
    assert(patch(known, want_fast, 0, &fast) && !fast && !memcmp(fw, image, sizeof(fw)));
    assert(patch(known, image, 0, &fast) && !fast && !memcmp(fw, image, sizeof(fw)));
    /* -1 keeps what it is */
    assert(patch(known, image, -1, &fast) && !fast && !memcmp(fw, image, sizeof(fw)));
    assert(patch(known, want_fast, -1, &fast) && fast && !memcmp(fw, want_fast, sizeof(fw)));

    /* an older version of the code: longer, and with other jumps to it */
    static uint8_t old[CC2544_FW_SIZE];
    memcpy(old, want_fast, sizeof(old));
    memset(old + ORG, 0x77, 64);
    old[own->hooks[0].addr + 2] ^= 0x10;
    assert(patch(known, old, -1, &fast) && fast && !memcmp(fw, want_fast, sizeof(fw)));
    assert(patch(known, old, 0, &fast) && !fast && !memcmp(fw, image, sizeof(fw)));

    /* one other byte of the firmware: not known */
    memcpy(old, image, sizeof(old));
    old[0x1000] ^= 1;
    for (int want = -1; want <= 1; want++) assert(!patch(known, old, want, &fast));
}

/* --- cc2544_fw_change(): the chip is a file --- */

char cc2544_test_chip[256];
static char pending[256];
static int chip_writes, cut_at = -1; /* the page at which a write of the chip stops; -1 none */

static bool load(const char *path, uint8_t *image) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) return false;
    bool ok = read(fd, image, CC2544_FW_SIZE) == CC2544_FW_SIZE;
    close(fd);
    return ok;
}

static void store(const char *path, const uint8_t *image) {
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    assert(fd >= 0 && pwrite(fd, image, CC2544_FW_SIZE, 0) == CC2544_FW_SIZE);
    close(fd);
}

/* As harmony_cc2544_prog: page 0 erased first and written last. The firmware must be in pending. */
ssize_t __real_write(int fd, const void *buf, size_t n);
ssize_t __wrap_write(int fd, const void *buf, size_t n) {
    struct stat a, b;
    if (n != CC2544_FW_SIZE || fstat(fd, &a) || stat(cc2544_test_chip, &b) || a.st_ino != b.st_ino)
        return __real_write(fd, buf, n);
    static uint8_t saved[CC2544_FW_SIZE], blank[1024];
    assert(load(pending, saved) && !memcmp(saved, buf, n) && "saved before the chip is written");
    chip_writes++;
    memset(blank, 0xff, sizeof(blank));
    assert(pwrite(fd, blank, 1024, 0) == 1024);
    for (int page = 1; page <= 28; page++) {
        if (page == cut_at) {
            errno = EIO;
            return -1;
        }
        if (page < 28) assert(pwrite(fd, (const uint8_t *)buf + page * 1024, 1024, page * 1024) == 1024);
    }
    assert(pwrite(fd, buf, 1024, 0) == 1024);
    return (ssize_t)n;
}

static void make_fast(const cc2544_change_t *own, const uint8_t *image, uint8_t *out) {
    memcpy(out, image, CC2544_FW_SIZE);
    memcpy(out + ORG, code, sizeof(code));
    for (int i = 0; i < 2; i++) memcpy(out + own->hooks[i].addr, own->hooks[i].fast, 3);
}

static cc2544_fw_result_t change(const cc2544_change_t *known, int want, bool *fast) {
    chip_writes = 0;
    return cc2544_fw_change(known, pending, want, fast);
}

static void check_change(const cc2544_change_t *first, const cc2544_change_t *next) {
    static uint8_t chip[CC2544_FW_SIZE], fast_stock[CC2544_FW_SIZE], fast_other[CC2544_FW_SIZE];
    char dir[] = "/tmp/test_cc2544_fw.XXXXXX";
    assert(mkdtemp(dir));
    snprintf(cc2544_test_chip, sizeof(cc2544_test_chip), "%s/chip", dir);
    snprintf(pending, sizeof(pending), "%s/radio_pending.bin", dir);
    make_fast(first, stock, fast_stock);
    make_fast(next, other, fast_other);
    bool fast;

    /* nothing asked and nothing cut: nothing written */
    store(cc2544_test_chip, stock);
    assert(change(first, -1, &fast) == CC2544_FW_NONE && chip_writes == 0);

    /* stock to fast */
    assert(change(first, 1, &fast) == CC2544_FW_DONE && fast && chip_writes == 1);
    assert(load(cc2544_test_chip, chip) && !memcmp(chip, fast_stock, sizeof(chip)));
    assert(access(pending, F_OK) != 0);

    /* back to stock, cut at page 10 each try: the file stays, the next start finishes it */
    cut_at = 10;
    assert(change(first, 0, &fast) == CC2544_FW_FAILED && chip_writes == 3);
    assert(load(pending, chip) && !memcmp(chip, stock, sizeof(chip)) && "the file is kept");
    cut_at = -1;
    assert(change(first, -1, &fast) == CC2544_FW_DONE && !fast && chip_writes == 1);
    assert(load(cc2544_test_chip, chip) && !memcmp(chip, stock, sizeof(chip)));
    assert(access(pending, F_OK) != 0);

    /* cut with all pages but page 0 written, then a new wish: it is taken from the file's firmware */
    cut_at = 28;
    assert(change(first, 1, &fast) == CC2544_FW_FAILED);
    cut_at = -1;
    assert(change(first, 0, &fast) == CC2544_FW_DONE && !fast);
    assert(load(cc2544_test_chip, chip) && !memcmp(chip, stock, sizeof(chip)));

    /* a pending file of the other model (a backup) on a chip with its own known firmware: only the
     * choice is taken from the file */
    store(cc2544_test_chip, other);
    store(pending, fast_stock);
    assert(change(first, -1, &fast) == CC2544_FW_DONE && fast);
    assert(load(cc2544_test_chip, chip) && !memcmp(chip, fast_other, sizeof(chip)));

    /* a file that is no known firmware: removed, nothing written */
    memcpy(chip, stock, sizeof(chip));
    chip[0x1000] ^= 1;
    store(pending, chip);
    assert(change(first, -1, &fast) == CC2544_FW_FAILED && chip_writes == 0 && access(pending, F_OK) != 0);

    /* a chip that is no known firmware: nothing written, no file */
    store(cc2544_test_chip, chip);
    assert(change(first, 1, &fast) == CC2544_FW_UNKNOWN && chip_writes == 0 && access(pending, F_OK) != 0);

    unlink(cc2544_test_chip);
    rmdir(dir);
}

int main(void) {
    for (int i = 0; i < END; i++) {
        stock[i] = (uint8_t)(i * 7 + (i >> 8));
        other[i] = (uint8_t)(i * 5 + (i >> 8) + 3);
    }
    memset(stock + END, 0xff, sizeof(stock) - END);
    memset(other + END, 0xff, sizeof(other) - END);

    cc2544_change_t first, next;
    describe(&first, stock, VERSION_AT);
    describe(&next, other, 0);
    first.next = &next;
    check(&first, &first, stock);
    check(&first, &next, other);

    /* the version byte is not in the checksum and stays as it is */
    stock[VERSION_AT] ^= 0x55;
    check(&first, &first, stock);

    check_change(&first, &next);

    first.next = NULL;
    bool fast;
    assert(!patch(&first, other, 1, &fast));
    printf("[+] test_cc2544_fw: stock, fast, older code, next firmware, unknown firmware, cut writes\n");
    return 0;
}
