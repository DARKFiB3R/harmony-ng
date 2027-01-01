#ifndef RF_RADIO_FW_H
#define RF_RADIO_FW_H

#include "cc2544_fw.h"

/* POST /api/rf/radio-firmware: changes the firmware of the Hub's radio chip (cc2544_fw.h). The route
 * leaves the wish here and hub_rf restarts; rf_radio_fw_run() does the work before the radio is
 * opened. */
#define RF_RADIO_FW_WISH "/tmp/hub_rf_radio_firmware"

/* At the start, with /dev/rfspi not open. About a minute, also without Bluetooth: the radio's reset
 * line also resets the Bluetooth chip. */
void rf_radio_fw_run(void);

#endif
