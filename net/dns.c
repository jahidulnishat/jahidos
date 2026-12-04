/* dns.c - Domain Name System client: ask the DNS server (from DHCP) for
 * the "A" record (IPv4 address) of a name, over UDP port 53.
 *
 * A question looks like: 12-byte header, then the name as length-prefixed
 * labels ("\7example\3com\0"), type A, class IN. The answer repeats the
 * question and adds resource records; names there may be "compressed"
 * (a 2-byte pointer, top bits 11, to a name earlier in the message).
 */
#include "net/dns.h"
#include "net/net.h"
#include "net/udp.h"
#include "drivers/timer.h"
#include "kernel/task.h"
#include "lib/string.h"

#define DNS_PORT 53
#define TYPE_A   1
#define CLASS_IN 1

struct dns_header { uint16_t id, flags, qdcount, ancount, nscount, arcount; } __attribute__((packed));

static uint16_t query_id;
static volatile int answered;          /* 1 = got an address, -1 = the server said no */
static volatile uint32_t answer_ip;

/* Skip a (maybe compressed) name; returns the position after it, or 0 */
static uint32_t skip_name(const uint8_t *msg, uint32_t len, uint32_t pos) {
    while (pos < len) {
        uint8_t n = msg[pos];
        if (n == 0) return pos + 1;
        if ((n & 0xC0) == 0xC0) return pos + 2 <= len ? pos + 2 : 0;   /* pointer: ends the name */
        pos += 1 + n;
    }
    return 0;
}

static void handler(uint32_t src_ip, uint16_t src_port, const uint8_t *msg, uint32_t len) {
    (void)src_ip; (void)src_port;
    if (len < sizeof(struct dns_header)) return;
    const struct dns_header *h = (const struct dns_header *)msg;
    if (ntohs(h->id) != query_id || !(ntohs(h->flags) & 0x8000)) return;   /* not our answer */
    if ((ntohs(h->flags) & 0x000F) != 0) { answered = -1; return; }       /* error, e.g. no such name */

    uint32_t pos = sizeof *h;
    for (int q = 0; q < ntohs(h->qdcount); q++) {                         /* skip the question */
        if (!(pos = skip_name(msg, len, pos))) return;
        pos += 4;
    }
    for (int a = 0; a < ntohs(h->ancount) && pos < len; a++) {
        if (!(pos = skip_name(msg, len, pos)) || pos + 10 > len) return;
        uint16_t type = (uint16_t)(msg[pos] << 8 | msg[pos + 1]);
        uint16_t rdlen = (uint16_t)(msg[pos + 8] << 8 | msg[pos + 9]);
        pos += 10;
        if (pos + rdlen > len) return;
        if (type == TYPE_A && rdlen == 4) {      /* skip CNAMEs etc. until the address */
            answer_ip = (uint32_t)msg[pos] << 24 | msg[pos + 1] << 16 | msg[pos + 2] << 8 | msg[pos + 3];
            answered = 1;
            return;
        }
        pos += rdlen;
    }
    answered = -1;
}

int dns_resolve(const char *name, uint32_t *ip) {
    if (net_parse_ip(name, ip)) return 0;        /* already an address */
    if (!net_cfg.dns || strlen(name) > 200) return -1;

    uint8_t q[512];
    struct dns_header *h = (struct dns_header *)q;
    memset(h, 0, sizeof *h);
    query_id = (uint16_t)(timer_ticks() * 40503u);
    h->id = htons(query_id);
    h->flags = htons(0x0100);                    /* recursion desired */
    h->qdcount = htons(1);
    uint32_t pos = sizeof *h;
    const char *label = name;
    while (*label) {                             /* "example.com" -> \7example\3com\0 */
        const char *dot = label;
        while (*dot && *dot != '.') dot++;
        uint32_t n = (uint32_t)(dot - label);
        if (n == 0 || n > 63) return -1;
        q[pos++] = (uint8_t)n;
        memcpy(q + pos, label, n);
        pos += n;
        label = *dot ? dot + 1 : dot;
    }
    q[pos++] = 0;
    q[pos++] = 0; q[pos++] = TYPE_A;
    q[pos++] = 0; q[pos++] = CLASS_IN;

    uint16_t port = udp_free_port();
    if (udp_bind(port, handler) < 0) return -1;
    int result = -1;
    for (int attempt = 0; attempt < 2 && result < 0; attempt++) {
        answered = 0;
        if (udp_send(net_cfg.dns, port, DNS_PORT, q, pos) < 0) break;
        for (int wait = 0; wait < 200 && !answered; wait++) task_sleep_ms(10);   /* 2 s */
        if (answered == 1) { *ip = answer_ip; result = 0; }
        if (answered == -1) break;               /* a clear "no": don't ask again */
    }
    udp_unbind(port);
    return result;
}
