#ifndef CC2544_FW_H
#define CC2544_FW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/utsname.h>
#include <unistd.h>

/* The firmware of the CC2544 radio chip, changed by the device itself: a screen remote
 * (remote/remote_radio.c) or a Hub (rf_radio_fw.c) adds the code of tools/cc2544 to the firmware that
 * it reads from its own chip, or takes it out again. Logitech's firmware is not in these programs. */
#define CC2544_FW_SIZE (28 * 1024)

/* What is added to one stock firmware (cc2544_fast.h, generated) */
typedef struct cc2544_change {
    const struct cc2544_change *next; /* the same for another stock firmware of this device, or NULL */
    uint16_t end;              /* of the stock firmware; 0xff behind it */
    uint16_t org;              /* of the added code */
    const uint8_t *code;
    uint16_t code_size;
    uint16_t version_bytes[3]; /* not in the checksum; 0: none */
    uint8_t sha256[32];        /* of the stock firmware up to end */
    uint8_t hook_count;
    struct { uint16_t addr; uint8_t stock[3], fast[3]; } hooks[8];
} cc2544_change_t;

typedef enum {
    CC2544_FW_NONE = 0, /* nothing was asked for */
    CC2544_FW_DONE,
    CC2544_FW_FAILED,   /* a pending firmware is written at the next start */
    CC2544_FW_UNKNOWN,  /* not the stock firmware that the change is for; nothing was written */
} cc2544_fw_result_t;

/* This system has the programmer (harmony_cc2544_prog.ko) */
#ifndef CC2544_PROG_KO /* a format with the kernel release; tests give their own */
#define CC2544_PROG_KO "/lib/modules/%.64s/updates/harmony_cc2544_prog.ko"
#endif
static inline bool cc2544_fw_supported(void) {
    struct utsname u;
    char path[160];
    if (uname(&u) != 0) return false;
    snprintf(path, sizeof(path), CC2544_PROG_KO, u.release);
    return access(path, F_OK) == 0;
}

/* Turns fw (28 KB), stock or changed before, into the fast (want 1) or the stock firmware (0), or
 * the newest version of what it is (-1); *fast tells which. False, with fw not usable, when it is no
 * firmware that the change or a next one is for. */
bool cc2544_fw_patch(const cc2544_change_t *change, uint8_t *fw, int want, bool *fast);

/* There is something to do: a firmware was asked for (want 1 fast, 0 stock, -1 none), a write was
 * cut, or the programmer was left in the place of the radio's driver */
bool cc2544_fw_due(const char *pending, int want);

/* Does it; nothing may have /dev/rfspi open. The firmware to write is kept in the file pending
 * until it is on the chip and was read back, so the next start finishes a write that was cut.
 * *fast tells what CC2544_FW_DONE wrote. Takes about a minute. */
cc2544_fw_result_t cc2544_fw_change(const cc2544_change_t *change, const char *pending, int want, bool *fast);

#endif
