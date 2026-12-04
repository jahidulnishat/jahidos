/* net.h - the network stack's core: configuration, byte order, Ethernet.
 *
 * Layers (each its own file in net/):
 *   e1000 card -> Ethernet (net.c) -> ARP (arp.c) / IPv4 + ICMP (ipv4.c)
 *              -> UDP (udp.c) -> DHCP (dhcp.c), DNS (dns.c)
 * IP addresses are kept in HOST byte order in variables (10.0.2.15 =
 * 0x0A00020F) and converted with htonl() only when written into a packet.
 */
#ifndef NET_NET_H
#define NET_NET_H
#include <stdint.h>

#define IP(a, b, c, d) ((uint32_t)(a) << 24 | (uint32_t)(b) << 16 | (uint32_t)(c) << 8 | (uint32_t)(d))
#define IP_BROADCAST   0xFFFFFFFFu

#define ETH_TYPE_IPV4  0x0800
#define ETH_TYPE_ARP   0x0806
#define ETH_HEADER     14
#define ETH_MTU        1500         /* largest IP packet in one frame */

struct net_config {
    uint8_t  mac[6];
    uint32_t ip, netmask, gateway, dns;   /* 0 until DHCP (or ifconfig) sets them */
};

extern struct net_config net_cfg;

static inline uint16_t htons(uint16_t v) { return (uint16_t)(v << 8 | v >> 8); }
static inline uint16_t ntohs(uint16_t v) { return htons(v); }
static inline uint32_t htonl(uint32_t v) {
    return v << 24 | (v & 0xFF00) << 8 | (v >> 8 & 0xFF00) | v >> 24;
}
static inline uint32_t ntohl(uint32_t v) { return htonl(v); }

int  net_init(void);                  /* find the card, start the network task; 1 = ok */
int  net_up(void);                    /* card present? */
/* Send one Ethernet frame. dst = 6-byte MAC; payload up to ETH_MTU bytes. */
int  net_send_eth(const uint8_t *dst, uint16_t type, const void *payload, uint32_t len);

/* Internet checksum (one's complement sum of 16-bit words). `start` lets
 * you add a pseudo-header sum first (UDP); use 0 otherwise. */
uint16_t net_checksum(const void *data, uint32_t len, uint32_t start);
uint32_t net_checksum_add(const void *data, uint32_t len, uint32_t sum);   /* the raw sum */

/* "10.0.2.15" <-> address. net_parse_ip returns 1 if it was an address. */
void net_format_ip(uint32_t ip, char *out);       /* out: 16 bytes */
int  net_parse_ip(const char *s, uint32_t *ip);
void net_format_mac(const uint8_t *mac, char *out); /* out: 18 bytes */

#endif
