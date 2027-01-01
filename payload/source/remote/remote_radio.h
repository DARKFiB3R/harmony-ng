#ifndef REMOTE_RADIO_H
#define REMOTE_RADIO_H

#include "cc2544_fw.h"

/* Settings > System > Faster radio: changes the firmware of the radio chip (cc2544_fw.h). The page
 * restarts remote_ui with one of the two options, and remote_radio_run() does the work before the
 * radio is opened. */
#define RADIO_FAST_OPTION  "--radio-fast"
#define RADIO_STOCK_OPTION "--radio-stock"
/* The firmware being written, kept until it is on the chip: a start that finds it writes it again.
 * Both files are not named remote_*, so a factory reset keeps them: it does not change the chip, and
 * nothing else can repair one. */
#define RADIO_PENDING_FILE "/data/radio_pending.bin"
/* There while the chip has the loop */
#define RADIO_FAST_FILE    "/data/radio_fast"

static inline bool remote_radio_is_fast(void) { return access(RADIO_FAST_FILE, F_OK) == 0; }

/* At the start, with the screen open and /dev/rfspi not: writes the firmware asked for (1 fast,
 * 0 stock) or, with -1, only one that a cut left. Takes about a minute, feeds the watchdog. */
void remote_radio_run(int want);

#endif
