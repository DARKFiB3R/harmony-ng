/* bt_page_once.h - a page from another BD_ADDR on the Hub's own chip (CSR8811, --bcsp) */
#ifndef BT_PAGE_ONCE_H
#define BT_PAGE_ONCE_H

#include <stdint.h>
#include "bluetooth.h"

/* main() calls it first: the UART of --bcsp */
void bt_page_once_init(const char *tty, uint32_t baud);

/* bt_page_own_chip (bt_cmd.h). Gives the chip the address and restarts it, then this process starts itself again as
 * "hub_btstack --bcsp <tty> --page <target> <address>". csr_set_addr: the CSR command that
 * sets the address. */
void bt_page_once_start(const bd_addr_t target, const bd_addr_t from, const uint8_t *csr_set_addr, int len);

/* That second start: pages the target from the address and returns the exit code. The supervisor
 * loads the chip's settings with the Hub's own address before the next start, as before each. */
int bt_page_once_run(const char *target, const char *from);

#endif
