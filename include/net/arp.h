/* arp.h - ARP: which MAC address has this IP address (on our network)? */
#ifndef NET_ARP_H
#define NET_ARP_H
#include <stdint.h>

void arp_input(const uint8_t *packet, uint32_t len);   /* from the network task */
/* Find the MAC for an IP on our network: from the cache, or ask and wait
 * (about 3 s at most). 0 = found, -1 = nobody answered. */
int  arp_resolve(uint32_t ip, uint8_t *mac);
void arp_print(void);                                  /* the cache, for `arp` */

#endif
