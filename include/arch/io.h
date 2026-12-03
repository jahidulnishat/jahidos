/* io.h - talk to hardware through I/O ports */
#ifndef ARCH_IO_H
#define ARCH_IO_H
#include <stdint.h>

/* Send one byte to a hardware port */
static inline void outb(uint16_t port, uint8_t val) {
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}

/* Read one byte from a hardware port */
static inline uint8_t inb(uint16_t port) {
    uint8_t ret;
    __asm__ volatile ("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

#endif
