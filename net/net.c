/* net.c - the core of the network stack: Ethernet frames in and out.
 *
 * Receiving: the e1000's interrupt only posts a semaphore. The network
 * task ("net") wakes up, takes every frame the card has, and hands each
 * one to ARP or IPv4 by its Ethernet type. So all protocol work runs in
 * a normal task (it may lock, sleep, send replies), never in the IRQ.
 * Sending can happen from any task (the driver locks its ring).
 */
#include "net/net.h"
#include "net/arp.h"
#include "net/ipv4.h"
#include "drivers/e1000.h"
#include "kernel/task.h"
#include "kernel/sync.h"
#include "lib/string.h"
#include "lib/kprintf.h"

struct net_config net_cfg;

struct eth_header {
    uint8_t  dst[6], src[6];
    uint16_t type;
} __attribute__((packed));

static struct semaphore rx_ready = SEMAPHORE_INIT(0);

static void rx_interrupt(void) { sem_post(&rx_ready); }   /* from the card's IRQ */

static void eth_input(uint8_t *frame, uint32_t len) {
    if (len < ETH_HEADER) return;
    struct eth_header *h = (struct eth_header *)frame;
    switch (ntohs(h->type)) {
    case ETH_TYPE_ARP:  arp_input(frame + ETH_HEADER, len - ETH_HEADER); break;
    case ETH_TYPE_IPV4: ipv4_input(frame + ETH_HEADER, len - ETH_HEADER); break;
    }
}

static void net_task(void *arg) {
    (void)arg;
    static uint8_t frame[2048];
    for (;;) {
        sem_wait(&rx_ready);
        int n;
        while ((n = e1000_receive(frame, sizeof frame)) != 0)
            if (n > 0) eth_input(frame, (uint32_t)n);
    }
}

int net_init(void) {
    if (!e1000_init()) return 0;
    memcpy(net_cfg.mac, e1000_mac(), 6);
    e1000_set_rx_callback(rx_interrupt);
    if (task_create("net", net_task, 0, 0) < 0) return 0;
    sem_post(&rx_ready);                         /* look once for frames that came early */
    return 1;
}

int net_up(void) { return e1000_present(); }

int net_send_eth(const uint8_t *dst, uint16_t type, const void *payload, uint32_t len) {
    if (len > ETH_MTU) return -1;
    uint8_t frame[ETH_HEADER + ETH_MTU];
    struct eth_header *h = (struct eth_header *)frame;
    memcpy(h->dst, dst, 6);
    memcpy(h->src, net_cfg.mac, 6);
    h->type = htons(type);
    memcpy(frame + ETH_HEADER, payload, len);
    return e1000_send(frame, ETH_HEADER + len);
}

uint32_t net_checksum_add(const void *data, uint32_t len, uint32_t sum) {
    const uint8_t *p = data;
    for (; len > 1; len -= 2, p += 2) sum += (uint32_t)(p[0] << 8 | p[1]);
    if (len) sum += (uint32_t)p[0] << 8;         /* odd length: pad with a zero byte */
    return sum;
}

uint16_t net_checksum(const void *data, uint32_t len, uint32_t start) {
    uint32_t sum = net_checksum_add(data, len, start);
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);   /* fold the carries back in */
    return htons((uint16_t)~sum);                /* ready to store in a packet */
}

void net_format_ip(uint32_t ip, char *out) {
    ksnprintf(out, 16, "%u.%u.%u.%u", ip >> 24, (ip >> 16) & 0xFF, (ip >> 8) & 0xFF, ip & 0xFF);
}

int net_parse_ip(const char *s, uint32_t *ip) {
    uint32_t v = 0;
    for (int part = 0; part < 4; part++) {
        if (*s < '0' || *s > '9') return 0;
        uint32_t n = 0;
        while (*s >= '0' && *s <= '9') { n = n * 10 + (uint32_t)(*s++ - '0'); if (n > 255) return 0; }
        v = v << 8 | n;
        if (part < 3 && *s++ != '.') return 0;
    }
    if (*s) return 0;
    *ip = v;
    return 1;
}

void net_format_mac(const uint8_t *m, char *out) {
    ksnprintf(out, 18, "%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
}
