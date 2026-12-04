/* udp.h - UDP: small datagrams to a port */
#ifndef NET_UDP_H
#define NET_UDP_H
#include <stdint.h>

/* Called in the network task for every datagram to the bound port */
typedef void (*udp_handler)(uint32_t src_ip, uint16_t src_port, const uint8_t *data, uint32_t len);

int  udp_bind(uint16_t port, udp_handler fn);       /* 0 = ok, -1 = taken / table full */
void udp_unbind(uint16_t port);
int  udp_send(uint32_t dst_ip, uint16_t src_port, uint16_t dst_port, const void *data, uint32_t len);
void udp_input(uint32_t src_ip, uint32_t dst_ip, const uint8_t *packet, uint32_t len);
uint16_t udp_free_port(void);                        /* a port number from 49152 up */

#endif
