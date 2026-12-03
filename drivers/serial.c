/* serial.c - COM1 driver.
 * Anything written here shows up in your Ubuntu terminal
 * when QEMU runs with "-serial stdio" (make run does this).
 */
#include "drivers/serial.h"
#include "arch/io.h"

#define COM1 0x3F8

int serial_init(void) {
    outb(COM1 + 1, 0x00);    /* disable interrupts               */
    outb(COM1 + 3, 0x80);    /* enable DLAB to set baud rate     */
    outb(COM1 + 0, 0x03);    /* divisor 3 -> 38400 baud (low)    */
    outb(COM1 + 1, 0x00);    /*                          (high)  */
    outb(COM1 + 3, 0x03);    /* 8 bits, no parity, 1 stop bit    */
    outb(COM1 + 2, 0xC7);    /* enable FIFO, clear it            */
    outb(COM1 + 4, 0x1E);    /* loopback mode to self-test       */
    outb(COM1 + 0, 0xAE);    /* send a test byte                 */
    if (inb(COM1 + 0) != 0xAE) return 1;   /* chip is faulty     */
    outb(COM1 + 4, 0x0F);    /* back to normal mode              */
    return 0;
}

static int transmit_empty(void) { return inb(COM1 + 5) & 0x20; }

void serial_putc(char c) {
    while (!transmit_empty()) { }   /* wait until chip is ready */
    if (c == '\n') outb(COM1, '\r');
    outb(COM1, (uint8_t)c);
}

void serial_write(const char *s) { while (*s) serial_putc(*s++); }

void serial_write_hex(uint32_t n) {
    const char *d = "0123456789ABCDEF";
    serial_write("0x");
    for (int i = 28; i >= 0; i -= 4) serial_putc(d[(n >> i) & 0xF]);
}
