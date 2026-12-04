/* tcp.c - the Transmission Control Protocol, client side.
 *
 * TCP turns IP's lost / duplicated / reordered packets into a reliable
 * stream. Every byte has a sequence number; the receiver ACKs the next
 * byte it expects, and the sender resends what was not ACKed in time.
 *
 *   connect:  SYN ->            we pick a start number (ISS)
 *             <- SYN+ACK        the server's start number, ACKs ours
 *             ACK ->            ESTABLISHED
 *   data:     segments both ways, each ACKed
 *   close:    FIN -> / <- FIN   each side says "no more data from me"
 *
 * Kept simple on purpose: we send one segment and wait for its ACK
 * before the next ("stop and wait", retransmitted after 500 ms), and we
 * keep only in-order data (out-of-order segments are dropped and the
 * sender resends them). Received data waits in a 16 KB ring per
 * connection; the free space is the "window" we advertise.
 *
 * tcp_input() runs in the network task; the other functions run in the
 * task that uses the connection. Shared fields are touched with
 * interrupts off (irq_save), which is our lock on one CPU.
 */
#include "net/tcp.h"
#include "net/net.h"
#include "net/ipv4.h"
#include "net/udp.h"
#include "drivers/timer.h"
#include "kernel/task.h"
#include "arch/irq.h"
#include "lib/string.h"

#define FIN 0x01
#define SYN 0x02
#define RST 0x04
#define PSH 0x08
#define ACK 0x10

#define RX_SIZE      16384
#define MSS          1460          /* largest segment payload we accept */
#define RETRY_MS     500
#define RETRIES      8

#define SEQ_LT(a, b)  ((int32_t)((a) - (b)) < 0)
#define SEQ_LEQ(a, b) ((int32_t)((a) - (b)) <= 0)

enum state { FREE, SYN_SENT, ESTABLISHED, CLOSED };

struct tcp_header {
    uint16_t src_port, dst_port;
    uint32_t seq, ack;
    uint8_t  offset;              /* header length in 4-byte words, in the top 4 bits */
    uint8_t  flags;
    uint16_t window, checksum, urgent;
} __attribute__((packed));

struct conn {
    volatile enum state state;
    uint32_t ip;
    uint16_t local_port, remote_port;
    uint32_t snd_una, snd_nxt;    /* oldest unACKed byte, next byte to send */
    uint32_t rcv_nxt;             /* next byte we expect */
    uint16_t peer_mss;
    volatile int peer_fin, reset;
    volatile uint32_t rx_head, rx_count;
    uint8_t  rx[RX_SIZE];         /* received, not yet read: ring (keep it last, see tcp_connect) */
};

static struct conn conns[TCP_MAX_CONNS];

static uint32_t rx_free(struct conn *c) { return RX_SIZE - c->rx_count; }

static uint32_t pseudo_sum(uint32_t src, uint32_t dst, uint32_t len) {
    uint32_t words[3] = { htonl(src), htonl(dst), htonl(IP_PROTO_TCP << 16 | len) };
    return net_checksum_add(words, sizeof words, 0);
}

/* Build and send one segment */
static int send_segment(struct conn *c, uint32_t seq, uint8_t flags, const void *data, uint32_t len) {
    uint8_t packet[sizeof(struct tcp_header) + 4 + MSS];
    struct tcp_header *h = (struct tcp_header *)packet;
    uint32_t hlen = sizeof *h + ((flags & SYN) ? 4 : 0);
    memset(h, 0, sizeof *h);
    h->src_port = htons(c->local_port); h->dst_port = htons(c->remote_port);
    h->seq = htonl(seq);
    h->ack = (flags & ACK) ? htonl(c->rcv_nxt) : 0;
    h->offset = (uint8_t)((hlen / 4) << 4);
    h->flags = flags;
    uint32_t win = rx_free(c);
    h->window = htons((uint16_t)(win > 65535 ? 65535 : win));
    if (flags & SYN) {                           /* option: our maximum segment size */
        uint8_t *o = packet + sizeof *h;
        o[0] = 2; o[1] = 4; o[2] = MSS >> 8; o[3] = MSS & 0xFF;
    }
    memcpy(packet + hlen, data, len);
    h->checksum = net_checksum(packet, hlen + len, pseudo_sum(net_cfg.ip, c->ip, hlen + len));
    return ipv4_send(c->ip, IP_PROTO_TCP, packet, hlen + len);
}

static int killed(void) { struct task *t = task_current(); return t && t->kill_pending; }

/* Wait (up to ms) until done(c) is true. 1 = done, 0 = timeout, TCP_ERR_* on reset/kill */
static int wait_until(struct conn *c, int (*done)(struct conn *), uint32_t ms) {
    uint32_t limit = timer_ticks() + (ms * TIMER_HZ + 999) / 1000;
    for (;;) {
        if (done(c)) return 1;
        if (c->reset) return TCP_ERR_REFUSED;
        if (killed()) return TCP_ERR_INTR;
        if ((int32_t)(timer_ticks() - limit) >= 0) return 0;
        task_sleep_ms(5);
    }
}

static int is_established(struct conn *c) { return c->state == ESTABLISHED; }
static int all_acked(struct conn *c)      { return c->snd_una == c->snd_nxt; }
static int has_data(struct conn *c)       { return c->rx_count > 0 || c->peer_fin; }

static struct conn *get(int h) {
    if (h < 0 || h >= TCP_MAX_CONNS || conns[h].state == FREE) return 0;
    return &conns[h];
}

int tcp_connect(uint32_t ip, uint16_t port) {
    uint32_t flags = irq_save();
    int h = -1;
    for (int i = 0; i < TCP_MAX_CONNS && h < 0; i++) if (conns[i].state == FREE) h = i;
    if (h < 0) { irq_restore(flags); return TCP_ERR_FULL; }
    struct conn *c = &conns[h];
    memset(c, 0, sizeof *c - sizeof c->rx);     /* everything but the buffer */
    c->ip = ip;
    c->remote_port = port;
    c->local_port = udp_free_port();             /* the same number range is fine for TCP */
    c->snd_una = timer_ticks() * 2654435761u;    /* initial sequence number: hard to guess */
    c->snd_nxt = c->snd_una + 1;                 /* the SYN counts as one byte */
    c->peer_mss = 536;
    c->state = SYN_SENT;
    irq_restore(flags);

    for (int attempt = 0; attempt < RETRIES / 2; attempt++) {
        if (send_segment(c, c->snd_una, SYN, 0, 0) < 0) { tcp_release(h); return TCP_ERR_NOROUTE; }
        int r = wait_until(c, is_established, 1000u << attempt);   /* 1, 2, 4, 8 s */
        if (r == 1) return h;
        if (r < 0) { tcp_release(h); return r; }
    }
    tcp_release(h);
    return TCP_ERR_TIMEOUT;
}

int tcp_send(int h, const void *data, uint32_t len) {
    struct conn *c = get(h);
    if (!c || c->state != ESTABLISHED) return TCP_ERR_CLOSED;
    const uint8_t *p = data;
    uint32_t sent = 0;
    while (sent < len) {
        uint32_t n = len - sent;
        uint32_t mss = c->peer_mss < MSS ? c->peer_mss : MSS;
        if (n > mss) n = mss;
        uint32_t seq = c->snd_nxt;
        c->snd_nxt += n;
        int r = 0;
        for (int attempt = 0; attempt < RETRIES && r == 0; attempt++) {   /* stop and wait */
            send_segment(c, seq, ACK | PSH, p + sent, n);
            r = wait_until(c, all_acked, RETRY_MS);
        }
        if (r <= 0) { c->state = CLOSED; return r < 0 ? r : TCP_ERR_TIMEOUT; }
        sent += n;
    }
    return (int)sent;
}

int tcp_recv(int h, void *buf, uint32_t max, uint32_t timeout_ms) {
    struct conn *c = get(h);
    if (!c) return TCP_ERR_CLOSED;
    int r = wait_until(c, has_data, timeout_ms);
    if (r < 0 && c->rx_count == 0) return r;
    if (r == 0) return TCP_ERR_TIMEOUT;

    uint32_t flags = irq_save();
    uint32_t before = rx_free(c), n = 0;
    uint8_t *out = buf;
    while (n < max && c->rx_count > 0) {
        out[n++] = c->rx[c->rx_head];
        c->rx_head = (c->rx_head + 1) % RX_SIZE;
        c->rx_count--;
    }
    int reopen = before < MSS && rx_free(c) >= MSS;
    irq_restore(flags);
    if (reopen && c->state == ESTABLISHED) send_segment(c, c->snd_nxt, ACK, 0, 0);   /* window update */
    return (int)n;                               /* 0 only after the peer's FIN */
}

int tcp_close(int h) {
    struct conn *c = get(h);
    if (!c) return TCP_ERR_CLOSED;
    int r = 0;
    if (c->state == ESTABLISHED && !c->reset) {
        uint32_t seq = c->snd_nxt;
        c->snd_nxt++;                            /* the FIN counts as one byte */
        for (int attempt = 0; attempt < 3 && r == 0; attempt++) {
            send_segment(c, seq, FIN | ACK, 0, 0);
            r = wait_until(c, all_acked, RETRY_MS);
        }
    }
    tcp_release(h);
    return r < 0 ? r : 0;
}

void tcp_release(int h) {
    if (h >= 0 && h < TCP_MAX_CONNS) conns[h].state = FREE;
}

/* ---------------- incoming segments (network task) ---------------- */

void tcp_input(uint32_t src_ip, uint32_t dst_ip, const uint8_t *packet, uint32_t len) {
    if (len < sizeof(struct tcp_header)) return;
    if (net_checksum(packet, len, pseudo_sum(src_ip, dst_ip, len)) != 0) return;
    const struct tcp_header *h = (const struct tcp_header *)packet;
    uint32_t hlen = (uint32_t)(h->offset >> 4) * 4;
    if (hlen < sizeof *h || hlen > len) return;

    struct conn *c = 0;
    for (int i = 0; i < TCP_MAX_CONNS && !c; i++)
        if (conns[i].state != FREE && conns[i].ip == src_ip &&
            conns[i].local_port == ntohs(h->dst_port) && conns[i].remote_port == ntohs(h->src_port))
            c = &conns[i];
    if (!c) return;                              /* not ours (we never listen) */

    uint32_t seq = ntohl(h->seq), ack = ntohl(h->ack);
    const uint8_t *data = packet + hlen;
    uint32_t dlen = len - hlen;

    if (h->flags & RST) { c->reset = 1; c->state = CLOSED; return; }

    if (c->state == SYN_SENT) {
        if ((h->flags & (SYN | ACK)) != (SYN | ACK) || ack != c->snd_nxt) return;
        for (uint32_t i = sizeof *h; i + 1 < hlen;) {           /* find the MSS option */
            uint8_t kind = packet[i];
            if (kind == 0) break;
            if (kind == 1) { i++; continue; }
            if (kind == 2 && packet[i + 1] == 4 && i + 4 <= hlen)
                c->peer_mss = (uint16_t)(packet[i + 2] << 8 | packet[i + 3]);
            if (packet[i + 1] < 2) break;
            i += packet[i + 1];
        }
        c->rcv_nxt = seq + 1;
        c->snd_una = ack;
        c->state = ESTABLISHED;
        send_segment(c, c->snd_nxt, ACK, 0, 0);  /* third step of the handshake */
        return;
    }
    if (c->state != ESTABLISHED) return;

    if ((h->flags & ACK) && SEQ_LT(c->snd_una, ack) && SEQ_LEQ(ack, c->snd_nxt)) c->snd_una = ack;

    /* in-order data (trim what we already have, keep what fits) */
    int send_ack = 0;
    if (dlen > 0 || (h->flags & FIN)) send_ack = 1;
    if (dlen > 0 && SEQ_LEQ(seq, c->rcv_nxt) && SEQ_LT(c->rcv_nxt, seq + dlen)) {
        uint32_t skip = c->rcv_nxt - seq;
        uint32_t n = dlen - skip;
        uint32_t flags = irq_save();
        if (n > rx_free(c)) n = rx_free(c);
        for (uint32_t i = 0; i < n; i++)
            c->rx[(c->rx_head + c->rx_count + i) % RX_SIZE] = data[skip + i];
        c->rx_count += n;
        c->rcv_nxt += n;
        irq_restore(flags);
    }
    if ((h->flags & FIN) && seq + dlen == c->rcv_nxt && !c->peer_fin) {
        c->rcv_nxt++;                            /* the FIN counts as one byte */
        c->peer_fin = 1;
    }
    if (send_ack) send_segment(c, c->snd_nxt, ACK, 0, 0);   /* also re-ACKs duplicates */
}

const char *tcp_strerror(int err) {
    switch (err) {
    case TCP_ERR_NOROUTE: return "no route to host";
    case TCP_ERR_REFUSED: return "connection refused / reset";
    case TCP_ERR_TIMEOUT: return "timed out";
    case TCP_ERR_FULL:    return "too many connections";
    case TCP_ERR_CLOSED:  return "not connected";
    case TCP_ERR_INTR:    return "interrupted";
    }
    return "unknown error";
}
