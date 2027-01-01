/* The firmware of the Hub's radio chip: rf_radio_fw.h */
#include "rf_radio_fw.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>

#define CC2544_HUB
#include "cc2544_fast.h"
#include "rf_state.h"

#define PENDING_FILE "/data/harmony/radio_pending.bin"
#define BT_LOCK "/tmp/hub_btstack.lock"

/* As init.sh (or hub_sup) does before its own reset of the chip. It starts Bluetooth again, chip and all, once
 * the lock is gone. */
static void stop_bluetooth(void) {
    if (system("killall -15 hub_btstack 2>/dev/null; sleep 1; killall -9 hub_btstack hciattach bccmd 2>/dev/null") < 0)
        printf("[-] Bluetooth was not stopped: %s\n", strerror(errno));
}

void rf_radio_fw_run(void) {
    int want = -1;
    FILE *f = fopen(RF_RADIO_FW_WISH, "r");
    if (f) {
        int c = fgetc(f);
        if (c == '0' || c == '1') want = c - '0';
        fclose(f);
        unlink(RF_RADIO_FW_WISH);
    }
    if (!cc2544_fw_due(PENDING_FILE, want)) return;
    /* A helper such as ps5-wake uses the Bluetooth chip; init.sh or hub_sup removes a lock that stays 120 s */
    int lock = -1;
    for (int i = 0; i < 150 && (lock = open(BT_LOCK, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644)) < 0; i++) sleep(1);
    if (lock < 0) {
        g_radio_fw_result = CC2544_FW_FAILED;
        g_radio_fw_pending = want;
        return;
    }
    close(lock);
    stop_bluetooth();
    bool fast;
    g_radio_fw_result = cc2544_fw_change(&cc2544_hub, PENDING_FILE, want, &fast);
    if (g_radio_fw_result == CC2544_FW_FAILED) /* the kept firmware is written again at the next start */
        g_radio_fw_pending = want >= 0 ? want : access(PENDING_FILE, F_OK) == 0 ? fast : -1;
    stop_bluetooth(); /* one started meanwhile lost its chip */
    unlink(BT_LOCK);
}
