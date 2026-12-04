/* arp.c - Address Resolution Protocol.
 *
 * To send an IP packet to 10.0.2.2 on our Ethernet we need its MAC
 * address. We broadcast "who has 10.0.2.2? tell 10.0.2.15" to everyone
 * (ff:ff:ff:ff:ff:ff); the owner answers with its MAC, which we keep in
 * a small cache. We also answer when someone asks for OUR address.
 */
#include "net/arp.h"
#include "net/net.h"
#include "kernel/task.h"
#include "drivers/timer.h"
#include "arch/irq.h"
#include "lib/string.h"
#include "lib/kprintf.h"

#define ARP_REQUEST 1
#define ARP_REPLY   2
#define CACHE_SIZE  16

struct arp_packet {
    uint16_t htype, ptype;        /* 1 = Ethernet, 0x0800 = IPv4 */
    uint8_t  hlen, plen;          /* 6, 4 */
    uint16_t op;
    uint8_t  sha[6]; uint32_t spa;   /* sender MAC + IP */
    uint8_t  tha[6]; uint32_t tpa;   /* target MAC + IP */
} __attribute__((packed));

static struct { uint32_t ip; uint8_t mac[6]; uint32_t tick; } cache[CACHE_SIZE];
static const uint8_t broadcast[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };

/* Remember ip -> mac (replace the same IP, a free slot, or the oldest) */
static void remember(uint32_t ip, const uint8_t *mac) {
    if (ip == 0) return;
    uint32_t flags = irq_save();
    int slot = -1;
    for (int i = 0; i < CACHE_SIZE && slot < 0; i++) if (cache[i].ip == ip) slot = i;   /* known */
    for (int i = 0; i < CACHE_SIZE && slot < 0; i++) if (!cache[i].ip) slot = i;        /* free */
    if (slot < 0) {                                                                      /* oldest */
        slot = 0;
        for (int i = 1; i < CACHE_SIZE; i++) if (cache[i].tick < cache[slot].tick) slot = i;
    }
    cache[slot].ip = ip;
    memcpy(cache[slot].mac, mac, 6);
    cache[slot].tick = timer_ticks();
    irq_restore(flags);
}

static int lookup(uint32_t ip, uint8_t *mac) {
    uint32_t flags = irq_save();
    for (int i = 0; i < CACHE_SIZE; i++)
        if (cache[i].ip == ip) { memcpy(mac, cache[i].mac, 6); irq_restore(flags); return 1; }
    irq_restore(flags);
    return 0;
}

static void send_arp(uint16_t op, const uint8_t *eth_dst, const uint8_t *tha, uint32_t tpa) {
    struct arp_packet p;
    p.htype = htons(1); p.ptype = htons(ETH_TYPE_IPV4);
    p.hlen = 6; p.plen = 4;
    p.op = htons(op);
    memcpy(p.sha, net_cfg.mac, 6); p.spa = htonl(net_cfg.ip);
    memcpy(p.tha, tha, 6);         p.tpa = htonl(tpa);
    net_send_eth(eth_dst, ETH_TYPE_ARP, &p, sizeof p);
}

void arp_input(const uint8_t *packet, uint32_t len) {
    if (len < sizeof(struct arp_packet)) return;
    const struct arp_packet *p = (const struct arp_packet *)packet;
    if (ntohs(p->htype) != 1 || ntohs(p->ptype) != ETH_TYPE_IPV4 || p->hlen != 6 || p->plen != 4) return;
    uint32_t sender = ntohl(p->spa), target = ntohl(p->tpa);
    remember(sender, p->sha);                    /* whoever talks, we learn its MAC */
    if (ntohs(p->op) == ARP_REQUEST && net_cfg.ip && target == net_cfg.ip)
        send_arp(ARP_REPLY, p->sha, p->sha, sender);   /* "10.0.2.15 is at <our MAC>" */
}

int arp_resolve(uint32_t ip, uint8_t *mac) {
    if (ip == IP_BROADCAST) { memcpy(mac, broadcast, 6); return 0; }
    for (int attempt = 0; attempt < 3; attempt++) {
        if (lookup(ip, mac)) return 0;
        static const uint8_t zero[6];
        send_arp(ARP_REQUEST, broadcast, zero, ip);
        for (int wait = 0; wait < 100; wait++) {         /* 1 s */
            task_sleep_ms(10);
            if (lookup(ip, mac)) return 0;
        }
    }
    return -1;
}

void arp_print(void) {
    kprintf("  IP address       MAC address        age\n");
    for (int i = 0; i < CACHE_SIZE; i++) {
        if (!cache[i].ip) continue;
        char ip[16], mac[18];
        net_format_ip(cache[i].ip, ip);
        net_format_mac(cache[i].mac, mac);
        kprintf("  %-15s  %s  %u s\n", ip, mac, (timer_ticks() - cache[i].tick) / TIMER_HZ);
    }
}
