/* e1000.h - Intel 82540EM ("e1000") network card, the one QEMU emulates */
#ifndef DRIVERS_E1000_H
#define DRIVERS_E1000_H
#include <stdint.h>

#define ETH_FRAME_MAX 1518                   /* largest Ethernet frame, without the CRC */

int  e1000_init(void);                       /* 1 = card found and running */
int  e1000_present(void);
const uint8_t *e1000_mac(void);              /* 6 bytes */
int  e1000_send(const void *frame, uint32_t len);       /* 0 = queued, -1 = error */
int  e1000_receive(void *buf, uint32_t max);           /* bytes of one frame, 0 = none waiting */
/* Called from the card's interrupt when frames arrived (keep it short) */
void e1000_set_rx_callback(void (*fn)(void));
void e1000_stats(uint32_t *rx, uint32_t *tx);

#endif
