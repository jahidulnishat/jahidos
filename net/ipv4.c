/* ipv4.c - the Internet Protocol (version 4) and ICMP.
 *
 * Every IP packet starts with a 20-byte header: version, length, a time
 * to live (TTL, minus one at every router), the protocol inside (ICMP,
 * UDP, ...), a checksum of the header, and the source and destination
 * addresses. A packet for an address outside our network goes to the
 * gateway's MAC; the gateway forwards it.
 *
 * ICMP: we answer pings (echo request -> echo reply) and can send them.
 * We do not reassemble fragments (rare on today's networks).
 */
#include "net/ipv4.h"
#include "net/net.h"
#include "net/arp.h"
#include "net/udp.h"
#include "net/tcp.h"
#include "drivers/timer.h"
#include "kernel/task.h"
#include "lib/string.h"

#define ICMP_ECHO_REPLY   0
#define ICMP_ECHO_REQUEST 8
#define PING_ID           0x4A4F            /* "JO": marks our pings */

struct ipv4_header {
    uint8_t  ver_ihl, tos;        /* 0x45 = version 4, 5 x 4-byte header */
    uint16_t total_len, id, frag;
    uint8_t  ttl, proto;
    uint16_t checksum;
    uint32_t src, dst;
} __attribute__((packed));

struct icmp_header {
    uint8_t  type, code;
    uint16_t checksum, id, seq;
} __attribute__((packed));

static uint16_t next_id = 1;

/* the latest ping answer, for icmp_ping() */
static volatile uint16_t reply_seq;
static volatile int reply_got;
static volatile uint8_t reply_ttl;

static int on_our_network(uint32_t ip) {
    return net_cfg.netmask && (ip & net_cfg.netmask) == (net_cfg.ip & net_cfg.netmask);
}

int ipv4_send(uint32_t dst, uint8_t proto, const void *payload, uint32_t len) {
    if (len > ETH_MTU - sizeof(struct ipv4_header)) return -1;
    uint8_t mac[6];
    uint32_t hop = dst;                          /* who gets the frame on our Ethernet */
    if (dst != IP_BROADCAST && !on_our_network(dst)) {
        if (!net_cfg.gateway) return -1;
        hop = net_cfg.gateway;
    }
    if (arp_resolve(hop, mac) < 0) return -1;

    uint8_t packet[ETH_MTU];
    struct ipv4_header *h = (struct ipv4_header *)packet;
    h->ver_ihl = 0x45; h->tos = 0;
    h->total_len = htons((uint16_t)(sizeof *h + len));
    h->id = htons(next_id++);
    h->frag = htons(0x4000);                     /* "don't fragment" */
    h->ttl = 64; h->proto = proto;
    h->checksum = 0;
    h->src = htonl(net_cfg.ip); h->dst = htonl(dst);
    h->checksum = net_checksum(h, sizeof *h, 0);
    memcpy(packet + sizeof *h, payload, len);
    return net_send_eth(mac, ETH_TYPE_IPV4, packet, sizeof *h + len);
}

static void icmp_input(uint32_t src, uint8_t ttl, const uint8_t *data, uint32_t len) {
    if (len < sizeof(struct icmp_header) || net_checksum(data, len, 0) != 0) return;
    const struct icmp_header *h = (const struct icmp_header *)data;
    if (h->type == ICMP_ECHO_REQUEST && h->code == 0) {
        uint8_t reply[ETH_MTU];                  /* same id, seq and data back */
        if (len > sizeof reply - 20) return;
        memcpy(reply, data, len);
        struct icmp_header *r = (struct icmp_header *)reply;
        r->type = ICMP_ECHO_REPLY;
        r->checksum = 0;
        r->checksum = net_checksum(reply, len, 0);
        ipv4_send(src, IP_PROTO_ICMP, reply, len);
    } else if (h->type == ICMP_ECHO_REPLY && ntohs(h->id) == PING_ID) {
        reply_seq = ntohs(h->seq);
        reply_ttl = ttl;
        reply_got = 1;
    }
}

void ipv4_input(const uint8_t *packet, uint32_t len) {
    if (len < sizeof(struct ipv4_header)) return;
    const struct ipv4_header *h = (const struct ipv4_header *)packet;
    uint32_t hlen = (uint32_t)(h->ver_ihl & 0x0F) * 4, total = ntohs(h->total_len);
    if ((h->ver_ihl >> 4) != 4 || hlen < 20 || total < hlen || total > len) return;
    if (net_checksum(h, hlen, 0) != 0) return;   /* damaged header */
    if (ntohs(h->frag) & 0x3FFF) return;         /* a fragment: not supported */
    uint32_t dst = ntohl(h->dst);
    /* ours, a broadcast, or (while DHCP runs and we have no address yet) anything */
    if (net_cfg.ip && dst != net_cfg.ip && dst != IP_BROADCAST &&
        dst != (net_cfg.ip | ~net_cfg.netmask)) return;

    const uint8_t *data = packet + hlen;
    uint32_t src = ntohl(h->src);
    switch (h->proto) {
    case IP_PROTO_ICMP: icmp_input(src, h->ttl, data, total - hlen); break;
    case IP_PROTO_UDP:  udp_input(src, ntohl(h->dst), data, total - hlen); break;
    case IP_PROTO_TCP:  tcp_input(src, ntohl(h->dst), data, total - hlen); break;
    }
}

int icmp_ping(uint32_t dst, uint16_t seq, uint32_t timeout_ms, uint32_t *rtt_ms, uint8_t *ttl) {
    uint8_t packet[sizeof(struct icmp_header) + 32];
    struct icmp_header *h = (struct icmp_header *)packet;
    h->type = ICMP_ECHO_REQUEST; h->code = 0;
    h->id = htons(PING_ID); h->seq = htons(seq);
    for (int i = 0; i < 32; i++) packet[sizeof *h + i] = (uint8_t)('a' + i % 26);   /* payload */
    h->checksum = 0;
    h->checksum = net_checksum(packet, sizeof packet, 0);

    reply_got = 0;
    uint32_t start = timer_ticks();
    if (ipv4_send(dst, IP_PROTO_ICMP, packet, sizeof packet) < 0) return -2;
    uint32_t limit = start + (timeout_ms * TIMER_HZ + 999) / 1000;
    while ((int32_t)(timer_ticks() - limit) < 0) {
        if (reply_got && reply_seq == seq) {
            *rtt_ms = (timer_ticks() - start) * (1000 / TIMER_HZ);
            *ttl = reply_ttl;
            return 0;
        }
        task_sleep_ms(1);                        /* about one tick */
    }
    return -1;
}
