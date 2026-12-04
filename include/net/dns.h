/* dns.h - look up a host name ("example.com") -> IPv4 address */
#ifndef NET_DNS_H
#define NET_DNS_H
#include <stdint.h>

/* 0 = found, -1 = no answer / no such name. "1.2.3.4" works without asking. */
int dns_resolve(const char *name, uint32_t *ip);

#endif
