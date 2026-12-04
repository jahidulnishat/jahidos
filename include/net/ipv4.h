/* ipv4.h - IPv4 packets and ICMP (ping) */
#ifndef NET_IPV4_H
#define NET_IPV4_H
#include <stdint.h>

#define IP_PROTO_ICMP 1
#define IP_PROTO_TCP  6
#define IP_PROTO_UDP  17

void ipv4_input(const uint8_t *packet, uint32_t len);          /* from the network task */
/* Send `len` bytes as one IPv4 packet: routed to the gateway if `dst` is
 * not on our network. 0 = sent, -1 = no route / no ARP answer / too big. */
int  ipv4_send(uint32_t dst, uint8_t proto, const void *payload, uint32_t len);

/* One ping (ICMP echo). 0 = answered (*rtt_ms, *ttl set), -1 = timeout, -2 = unreachable */
int  icmp_ping(uint32_t dst, uint16_t seq, uint32_t timeout_ms, uint32_t *rtt_ms, uint8_t *ttl);

#endif
