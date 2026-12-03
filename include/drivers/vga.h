/* drivers/vga.h - VGA text mode screen driver */
#ifndef DRIVERS_VGA_H
#define DRIVERS_VGA_H
#include <stdint.h>

enum color {
    BLACK = 0, BLUE = 1, GREEN = 2, CYAN = 3, RED = 4, MAGENTA = 5,
    BROWN = 6, LIGHT_GREY = 7, DARK_GREY = 8, LIGHT_BLUE = 9,
    LIGHT_GREEN = 10, LIGHT_CYAN = 11, LIGHT_RED = 12, PINK = 13,
    YELLOW = 14, WHITE = 15
};

void vga_set_color(enum color fg, enum color bg);
void vga_clear(void);
void vga_putc(char c);
void vga_write(const char *s);
void vga_write_num(uint32_t n, int base);
void vga_write_hex(uint32_t n);   /* always 0x + 8 digits */

#endif
