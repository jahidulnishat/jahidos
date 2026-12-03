/* kernel.c - JahidOS kernel (Phase 2: serial debug + GDT)
 * No libc here: every function we use, we write ourselves.
 */
#include <stdint.h>
#include <stddef.h>
#include "io.h"
#include "serial.h"
#include "gdt.h"

/* ---------- VGA text mode ---------- */
#define VGA_WIDTH  80
#define VGA_HEIGHT 25
static volatile uint16_t *const VGA = (uint16_t *)0xB8000;

enum color {
    BLACK = 0, BLUE = 1, GREEN = 2, CYAN = 3, RED = 4, MAGENTA = 5,
    BROWN = 6, LIGHT_GREY = 7, DARK_GREY = 8, LIGHT_BLUE = 9,
    LIGHT_GREEN = 10, LIGHT_CYAN = 11, LIGHT_RED = 12, PINK = 13,
    YELLOW = 14, WHITE = 15
};

static size_t row, col;
static uint8_t cur_color;

static inline uint8_t make_color(enum color fg, enum color bg) { return fg | bg << 4; }
static inline uint16_t vga_entry(char c, uint8_t color) { return (uint16_t)c | (uint16_t)color << 8; }

static void move_cursor(void) {
    uint16_t pos = row * VGA_WIDTH + col;
    outb(0x3D4, 0x0F); outb(0x3D5, (uint8_t)(pos & 0xFF));
    outb(0x3D4, 0x0E); outb(0x3D5, (uint8_t)(pos >> 8));
}

void term_set_color(enum color fg, enum color bg) { cur_color = make_color(fg, bg); }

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

/* Print an unsigned number in base 10 or 16 */
void term_write_num(uint32_t n, int base) {
    char buf[12]; int i = 0;
    const char *digits = "0123456789ABCDEF";
    if (n == 0) { term_putc('0'); return; }
    while (n) { buf[i++] = digits[n % base]; n /= base; }
    while (i--) term_putc(buf[i]);
}

/* ---------- Multiboot info (just the bits we need now) ---------- */
struct multiboot_info {
    uint32_t flags;
    uint32_t mem_lower;   /* KB below 1 MB */
    uint32_t mem_upper;   /* KB above 1 MB */
};

/* Print a status line on screen AND in the serial log */
static void ok(const char *msg) {
    term_set_color(LIGHT_GREEN, BLACK); term_write("[ ok ] ");
    term_set_color(LIGHT_GREY, BLACK);  term_write(msg); term_putc('\n');
    serial_write("[ ok ] "); serial_write(msg); serial_write("\n");
}

static void fail(const char *msg) {
    term_set_color(LIGHT_RED, BLACK);   term_write("[fail] ");
    term_set_color(LIGHT_GREY, BLACK);  term_write(msg); term_putc('\n');
    serial_write("[fail] "); serial_write(msg); serial_write("\n");
}

/* Read the current code segment register (to prove the GDT is live) */
static uint16_t read_cs(void) {
    uint16_t cs;
    __asm__ volatile ("mov %%cs, %0" : "=r"(cs));
    return cs;
}

/* ---------- Entry point (called from boot.asm) ---------- */
void kernel_main(uint32_t magic, struct multiboot_info *mbi) {
    term_set_color(LIGHT_GREY, BLACK);
    term_clear();
    int serial_ok = (serial_init() == 0);
    serial_write("\n=== JahidOS serial log ===\n");

    term_set_color(LIGHT_CYAN, BLACK);
    term_write("     _       _     _     _  ___  ____  \n");
    term_write("    | | __ _| |__ (_) __| |/ _ \\/ ___| \n");
    term_write(" _  | |/ _` | '_ \\| |/ _` | | | \\___ \\ \n");
    term_write("| |_| | (_| | | | | | (_| | |_| |___) |\n");
    term_write(" \\___/ \\__,_|_| |_|_|\\__,_|\\___/|____/ \n\n");
    term_set_color(YELLOW, BLACK);
    term_write("JahidOS v0.2 - booting...\n\n");

    if (magic != 0x2BADB002) {
        term_set_color(WHITE, RED);
        term_write("PANIC: not loaded by a Multiboot bootloader!\n");
        return;
    }
    ok("Multiboot handshake");
    ok("VGA text driver");
    if (serial_ok) ok("Serial debug port (COM1)");
    else           fail("Serial debug port (COM1)");

    gdt_init();
    ok("GDT loaded");
    serial_write("       CS = "); serial_write_hex(read_cs()); serial_write(" (expect 0x08)\n");

    if (mbi->flags & 0x1) {
        term_set_color(LIGHT_GREEN, BLACK); term_write("[ ok ] ");
        term_set_color(LIGHT_GREY, BLACK);  term_write("Memory detected: ");
        term_write_num((mbi->mem_upper + 1024) / 1024, 10);
        term_write(" MB\n");
        serial_write("[ ok ] Memory detected\n");
    }

    term_set_color(DARK_GREY, BLACK);
    term_write("\nNext up: IDT + exceptions (Phase 3)\n");
    term_set_color(WHITE, BLACK);
    term_write("\n> ");
}
