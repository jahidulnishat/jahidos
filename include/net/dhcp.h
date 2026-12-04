/* dhcp.h - get an IP address, netmask, gateway and DNS server automatically */
#ifndef NET_DHCP_H
#define NET_DHCP_H
#include <stdint.h>

/* Ask the network's DHCP server. Fills net_cfg. 0 = ok, -1 = no answer. */
int dhcp_configure(uint32_t timeout_ms);

#endif
