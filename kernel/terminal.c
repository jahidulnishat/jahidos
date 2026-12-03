/* terminal.c - VGA text mode driver.
 * The screen is an 80x25 array of 16-bit cells at address 0xB8000:
 * low byte = character, high byte = color (4 bits bg, 4 bits fg).
 */
#include <stddef.h>
#include "terminal.h"
#include "io.h"

#define VGA_WIDTH  80
#define VGA_HEIGHT 25
static volatile uint16_t *const VGA = (uint16_t *)0xB8000;

static size_t row, col;
static uint8_t cur_color = LIGHT_GREY | BLACK << 4;

static inline uint16_t vga_entry(char c, uint8_t color) {
    return (uint16_t)(uint8_t)c | (uint16_t)color << 8;
}

static void move_cursor(void) {
    uint16_t pos = row * VGA_WIDTH + col;
    outb(0x3D4, 0x0F); outb(0x3D5, (uint8_t)(pos & 0xFF));
    outb(0x3D4, 0x0E); outb(0x3D5, (uint8_t)(pos >> 8));
}

void term_set_color(enum color fg, enum color bg) { cur_color = fg | bg << 4; }

void term_clear(void) {
    for (size_t i = 0; i < VGA_WIDTH * VGA_HEIGHT; i++) VGA[i] = vga_entry(' ', cur_color);
    row = col = 0;
    move_cursor();
}

static void scroll(void) {
    for (size_t i = 0; i < VGA_WIDTH * (VGA_HEIGHT - 1); i++) VGA[i] = VGA[i + VGA_WIDTH];
    for (size_t x = 0; x < VGA_WIDTH; x++) VGA[(VGA_HEIGHT - 1) * VGA_WIDTH + x] = vga_entry(' ', cur_color);
    row = VGA_HEIGHT - 1;
}

void term_putc(char c) {
    if (c == '\n') { col = 0; row++; }
    else {
        VGA[row * VGA_WIDTH + col] = vga_entry(c, cur_color);
        if (++col == VGA_WIDTH) { col = 0; row++; }
    }
    if (row == VGA_HEIGHT) scroll();
    move_cursor();
}

void term_write(const char *s) { while (*s) term_putc(*s++); }

void term_write_num(uint32_t n, int base) {
    char buf[33]; int i = 0;
    const char *digits = "0123456789ABCDEF";
    if (n == 0) { term_putc('0'); return; }
    while (n) { buf[i++] = digits[n % base]; n /= base; }
    while (i--) term_putc(buf[i]);
}

void term_write_hex(uint32_t n) {
    const char *d = "0123456789ABCDEF";
    term_write("0x");
    for (int i = 28; i >= 0; i -= 4) term_putc(d[(n >> i) & 0xF]);
}
