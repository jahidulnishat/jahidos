/* tcp.h - TCP connections (client side): reliable, ordered byte streams */
#ifndef NET_TCP_H
#define NET_TCP_H
#include <stdint.h>

#define TCP_MAX_CONNS 8

/* Errors (negative); the system calls turn them into E* codes */
#define TCP_ERR_NOROUTE  -1     /* no gateway / ARP answer */
#define TCP_ERR_REFUSED  -2     /* the other side answered with RST */
#define TCP_ERR_TIMEOUT  -3
#define TCP_ERR_FULL     -4     /* no free connection slot */
#define TCP_ERR_CLOSED   -5     /* not connected (any more) */
#define TCP_ERR_INTR     -6     /* our task is being killed (Ctrl+C) */

int  tcp_connect(uint32_t ip, uint16_t port);                 /* handle >= 0, or TCP_ERR_* */
int  tcp_send(int h, const void *data, uint32_t len);         /* bytes sent (all), or error */
int  tcp_recv(int h, void *buf, uint32_t max, uint32_t timeout_ms);  /* bytes, 0 = end of stream */
int  tcp_close(int h);                                        /* polite close (FIN); frees it */
void tcp_release(int h);                                      /* just forget it (no packets) */
void tcp_input(uint32_t src_ip, uint32_t dst_ip, const uint8_t *packet, uint32_t len);
const char *tcp_strerror(int err);

#endif
