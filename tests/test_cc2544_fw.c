/* cc2544_fw_patch() on made-up firmwares: stock to fast and back, the newest code in place of an old
 * one, the next known firmware, and one that is not known. (tools/cc2544 tests it with real dumps.) */
#undef NDEBUG
#include <assert.h>
#include <string.h>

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

    first.next = NULL;
    bool fast;
    assert(!patch(&first, other, 1, &fast));
    printf("[+] test_cc2544_fw: stock, fast, older code, next firmware, unknown firmware\n");
    return 0;
}
