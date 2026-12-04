/* dhcp.c - Dynamic Host Configuration Protocol (client).
 *
 * A computer without an address shouts (broadcast, from 0.0.0.0, UDP port
 * 68 -> 67):
 *   DISCOVER  "I am 52:54:00:12:34:56, who can give me an address?"
 *   OFFER     server: "you can have 10.0.2.15"
 *   REQUEST   "then I take 10.0.2.15, from you"
 *   ACK       server: "it is yours; netmask, gateway and DNS are ..."
 * The message is the old BOOTP format plus "options" (type, length, value).
 */
#include "net/dhcp.h"
#include "net/net.h"
#include "net/udp.h"
#include "drivers/timer.h"
#include "kernel/task.h"
#include "lib/string.h"

#define CLIENT_PORT 68
#define SERVER_PORT 67
#define MAGIC       0x63825363

#define DISCOVER 1
#define OFFER    2
#define REQUEST  3
#define ACK      5
#define NAK      6

#define OPT_NETMASK   1
#define OPT_ROUTER    3
#define OPT_DNS       6
#define OPT_REQ_IP    50
#define OPT_MSG_TYPE  53
#define OPT_SERVER_ID 54
#define OPT_PARAMS    55
#define OPT_END       255

struct dhcp_msg {
    uint8_t  op, htype, hlen, hops;   /* 1 = request, 1 = Ethernet, 6 */
    uint32_t xid;                     /* transaction id: matches answers to us */
    uint16_t secs, flags;
    uint32_t ciaddr, yiaddr, siaddr, giaddr;   /* yiaddr = "your" address */
    uint8_t  chaddr[16];
    uint8_t  sname[64], file[128];
    uint32_t magic;
    uint8_t  options[312];
} __attribute__((packed));

static uint32_t xid;
/* what the server said (filled in by the handler in the network task) */
static volatile int got_type;
static volatile uint32_t got_ip, got_server, got_mask, got_router, got_dns;

static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

static void handler(uint32_t src_ip, uint16_t src_port, const uint8_t *data, uint32_t len) {
    (void)src_ip; (void)src_port;
    const struct dhcp_msg *m = (const struct dhcp_msg *)data;
    if (len < 240 || m->op != 2 || m->xid != htonl(xid) || m->magic != htonl(MAGIC)) return;
    int type = 0;
    uint32_t mask = 0, router = 0, dns = 0, server = 0;
    const uint8_t *o = m->options, *end = data + len;
    while (o < end && *o != OPT_END) {
        if (*o == 0) { o++; continue; }          /* padding */
        if (o + 2 > end || o + 2 + o[1] > end) break;
        uint8_t code = o[0], n = o[1];
        const uint8_t *v = o + 2;
        if (code == OPT_MSG_TYPE && n >= 1) type = v[0];
        if (code == OPT_NETMASK && n >= 4)   mask = get32(v);
        if (code == OPT_ROUTER && n >= 4)    router = get32(v);
        if (code == OPT_DNS && n >= 4)       dns = get32(v);
        if (code == OPT_SERVER_ID && n >= 4) server = get32(v);
        o += 2 + n;
    }
    got_ip = ntohl(m->yiaddr);
    got_mask = mask; got_router = router; got_dns = dns; got_server = server;
    got_type = type;                             /* last: the waiter checks this */
}

static int send_msg(int type, uint32_t requested, uint32_t server) {
    struct dhcp_msg m;
    memset(&m, 0, sizeof m);
    m.op = 1; m.htype = 1; m.hlen = 6;
    m.xid = htonl(xid);
    m.flags = htons(0x8000);                     /* please answer by broadcast (we have no IP) */
    memcpy(m.chaddr, net_cfg.mac, 6);
    m.magic = htonl(MAGIC);
    uint8_t *o = m.options;
    *o++ = OPT_MSG_TYPE; *o++ = 1; *o++ = (uint8_t)type;
    if (requested) { *o++ = OPT_REQ_IP; *o++ = 4; uint32_t v = htonl(requested); memcpy(o, &v, 4); o += 4; }
    if (server)    { *o++ = OPT_SERVER_ID; *o++ = 4; uint32_t v = htonl(server); memcpy(o, &v, 4); o += 4; }
    *o++ = OPT_PARAMS; *o++ = 3; *o++ = OPT_NETMASK; *o++ = OPT_ROUTER; *o++ = OPT_DNS;
    *o++ = OPT_END;
    return udp_send(IP_BROADCAST, CLIENT_PORT, SERVER_PORT, &m, sizeof m);
}

/* Wait until the handler saw a message of one of these types */
static int wait_for(int type, uint32_t timeout_ms) {
    uint32_t limit = timer_ticks() + timeout_ms * TIMER_HZ / 1000;
    while ((int32_t)(timer_ticks() - limit) < 0) {
        if (got_type == type || got_type == NAK) return got_type == type;
        task_sleep_ms(10);
    }
    return 0;
}

int dhcp_configure(uint32_t timeout_ms) {
    if (!net_up() || udp_bind(CLIENT_PORT, handler) < 0) return -1;
    net_cfg.ip = 0;                              /* we have no address while we ask */
    int ok = 0;
    for (int attempt = 0; attempt < 3 && !ok; attempt++) {
        xid = timer_ticks() * 2654435761u ^ (uint32_t)net_cfg.mac[5] << 8;
        got_type = 0;
        if (send_msg(DISCOVER, 0, 0) < 0 || !wait_for(OFFER, timeout_ms / 3)) continue;
        uint32_t offered = got_ip, server = got_server;
        got_type = 0;
        if (send_msg(REQUEST, offered, server) < 0 || !wait_for(ACK, timeout_ms / 3)) continue;
        net_cfg.ip = got_ip;
        net_cfg.netmask = got_mask ? got_mask : IP(255, 255, 255, 0);
        net_cfg.gateway = got_router;
        net_cfg.dns = got_dns;
        ok = 1;
    }
    udp_unbind(CLIENT_PORT);
    return ok ? 0 : -1;
}
