#ifndef REMOTE_RADIO_H
#define REMOTE_RADIO_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/utsname.h>
#include <unistd.h>

/* Settings > System > Faster radio: adds the fast receive loop (tools/cc2544/fast_v72.asm) to the
 * firmware of the radio chip, or takes it out again. Logitech's firmware is not in this program:
 * the remote reads it from its own chip. The page restarts remote_ui with one of the two options,
 * and remote_radio_run() does the work before the radio is opened. */
#define RADIO_FAST_OPTION  "--radio-fast"
#define RADIO_STOCK_OPTION "--radio-stock"
/* The firmware being written, kept until it is on the chip: a start that finds it writes it again.
 * Both files are not named remote_*, so a factory reset keeps them: it does not change the chip, and
 * nothing else can repair one. */
#define RADIO_PENDING_FILE "/data/radio_pending.bin"
/* There while the chip has the loop */
#define RADIO_FAST_FILE    "/data/radio_fast"

/* The remote's system has the programmer (harmony_cc2544_prog.ko) */
static inline bool remote_radio_supported(void) {
    struct utsname u;
    char path[160];
    if (uname(&u) != 0) return false;
    snprintf(path, sizeof(path), "/lib/modules/%.64s/updates/harmony_cc2544_prog.ko", u.release);
    return access(path, F_OK) == 0;
}

static inline bool remote_radio_is_fast(void) { return access(RADIO_FAST_FILE, F_OK) == 0; }

/* Turns fw (28 KB), stock or changed before, into the fast or the stock firmware. False, with fw
 * not usable, when it is not the firmware v72 that the change is for. */
bool remote_radio_patch(uint8_t *fw, bool fast);

/* At the start, with the screen open and /dev/rfspi not: writes the firmware asked for (1 fast,
 * 0 stock) or, with -1, only one that a cut left. Takes about a minute, feeds the watchdog. */
void remote_radio_run(int want);

#endif
