/*
 * hci_transport_bcsp.h - Userspace CSR BlueCore Serial Protocol (BCSP) transport
 * for BTstack. Lets hub_btstack talk directly to /dev/ttyS0 (CSR8811) without
 * bluetooth.ko, hci_uart.ko, ecc.ko, ecdh_generic.ko, crc16.ko, or hciattach.
 */
#ifndef HCI_TRANSPORT_BCSP_H
#define HCI_TRANSPORT_BCSP_H

#include <stdint.h>
#include "hci_transport.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    hci_transport_config_type_t type; /* HCI_TRANSPORT_CONFIG_UART */
    const char *device_path;          /* e.g. "/dev/ttyS0" */
    uint32_t baudrate;                /* default 115200 */
    int use_crc;                      /* 1 = enable 16-bit CCITT CRC (default 1) */
    int preopened_fd;                 /* >= 0 for tests/socketpair; -1 to open device_path */
} hci_transport_config_bcsp_t;

const hci_transport_t *hci_transport_bcsp_instance(void);

/* A warm reset of the chip, which keeps the settings in its RAM, whatever its last host left: that
 * host's link stays up in the chip, which then ignores the packets of a new one (they count from 0
 * again). The reset goes out without a link, once for each of the 8 packet numbers: one of them is the
 * one the chip waits for. Returns 0 when it was sent, and the chip is ready for a new link. */
int hci_transport_bcsp_reset_chip(const char *dev, uint32_t baud);

/* Exposed for unit testing of framing/checksum/CRC helpers */
uint8_t bcsp_header_checksum(uint8_t h0, uint8_t h1, uint8_t h2);
uint16_t bcsp_crc_ccitt(const uint8_t *data, int len);

#ifdef __cplusplus
}
#endif

#endif /* HCI_TRANSPORT_BCSP_H */
