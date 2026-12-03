/* serial.h - COM1 serial port, used for debug logs */
#ifndef DRIVERS_SERIAL_H
#define DRIVERS_SERIAL_H
#include <stdint.h>

int  serial_init(void);              /* returns 0 on success */
void serial_putc(char c);
void serial_write(const char *s);
void serial_write_hex(uint32_t n);

#endif
