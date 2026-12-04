/* udp.c - the User Datagram Protocol: IP + port numbers + a checksum.
 * No connection, no resend: one packet is one message. DHCP and DNS use it. */
#include "net/udp.h"
#include "net/net.h"
#include "net/ipv4.h"
#include "arch/irq.h"
#include "lib/string.h"

#define MAX_BINDINGS 8

struct udp_header { uint16_t src_port, dst_port, length, checksum; } __attribute__((packed));

static struct { uint16_t port; udp_handler fn; } bindings[MAX_BINDINGS];
static uint16_t next_port = 49152;

int udp_bind(uint16_t port, udp_handler fn) {
    uint32_t flags = irq_save();
    int slot = -1;
    for (int i = 0; i < MAX_BINDINGS; i++) {
        if (bindings[i].port == port) { irq_restore(flags); return -1; }
        if (!bindings[i].port && slot < 0) slot = i;
    }
    if (slot >= 0) { bindings[slot].port = port; bindings[slot].fn = fn; }
    irq_restore(flags);
    return slot >= 0 ? 0 : -1;
}

void udp_unbind(uint16_t port) {
    uint32_t flags = irq_save();
    for (int i = 0; i < MAX_BINDINGS; i++) if (bindings[i].port == port) bindings[i].port = 0;
    irq_restore(flags);
}

uint16_t udp_free_port(void) {
    uint32_t flags = irq_save();
    uint16_t p = next_port++;
    if (next_port == 0) next_port = 49152;       /* wrapped past 65535 */
    irq_restore(flags);
    return p;
}

/* The UDP checksum also covers a "pseudo-header": both IPs, protocol, length */
static uint32_t pseudo_sum(uint32_t src, uint32_t dst, uint32_t len) {
    uint32_t words[3] = { htonl(src), htonl(dst), htonl(IP_PROTO_UDP << 16 | len) };
    return net_checksum_add(words, sizeof words, 0);
}

int udp_send(uint32_t dst_ip, uint16_t src_port, uint16_t dst_port, const void *data, uint32_t len) {
    uint8_t packet[ETH_MTU];
    if (len > sizeof packet - 20 - sizeof(struct udp_header)) return -1;
    struct udp_header *h = (struct udp_header *)packet;
    uint32_t total = sizeof *h + len;
    h->src_port = htons(src_port); h->dst_port = htons(dst_port);
    h->length = htons((uint16_t)total);
    h->checksum = 0;
    memcpy(packet + sizeof *h, data, len);
    h->checksum = net_checksum(packet, total, pseudo_sum(net_cfg.ip, dst_ip, total));
    if (h->checksum == 0) h->checksum = 0xFFFF;  /* 0 would mean "no checksum" */
    return ipv4_send(dst_ip, IP_PROTO_UDP, packet, total);
}

void udp_input(uint32_t src_ip, uint32_t dst_ip, const uint8_t *packet, uint32_t len) {
    if (len < sizeof(struct udp_header)) return;
    const struct udp_header *h = (const struct udp_header *)packet;
    uint32_t total = ntohs(h->length);
    if (total < sizeof *h || total > len) return;
    if (h->checksum && net_checksum(packet, total, pseudo_sum(src_ip, dst_ip, total)) != 0) return;
    uint16_t port = ntohs(h->dst_port);
    udp_handler fn = 0;
    uint32_t flags = irq_save();
    for (int i = 0; i < MAX_BINDINGS; i++) if (bindings[i].port == port) fn = bindings[i].fn;
    irq_restore(flags);
    if (fn) fn(src_ip, ntohs(h->src_port), packet + sizeof *h, total - sizeof *h);
}
