/* kernel.c - JahidOS starter kernel (Phase 1: VGA text driver)
 * No libc here: every function we use, we write ourselves.
 */
#include <stdint.h>
#include <stddef.h>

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

/* Write a byte to an I/O port (used to move the blinking cursor) */
static inline void outb(uint16_t port, uint8_t val) {
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}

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

static void ok(const char *msg) {
    term_set_color(LIGHT_GREEN, BLACK); term_write("[ ok ] ");
    term_set_color(LIGHT_GREY, BLACK);  term_write(msg); term_putc('\n');
}

/* ---------- Entry point (called from boot.asm) ---------- */
void kernel_main(uint32_t magic, struct multiboot_info *mbi) {
    term_set_color(LIGHT_GREY, BLACK);
    term_clear();

    term_set_color(LIGHT_CYAN, BLACK);
    term_write("     _       _     _     _  ___  ____  \n");
    term_write("    | | __ _| |__ (_) __| |/ _ \\/ ___| \n");
    term_write(" _  | |/ _` | '_ \\| |/ _` | | | \\___ \\ \n");
    term_write("| |_| | (_| | | | | | (_| | |_| |___) |\n");
    term_write(" \\___/ \\__,_|_| |_|_|\\__,_|\\___/|____/ \n\n");
    term_set_color(YELLOW, BLACK);
    term_write("JahidOS v0.1 - booting...\n\n");

    if (magic != 0x2BADB002) {
        term_set_color(WHITE, RED);
        term_write("PANIC: not loaded by a Multiboot bootloader!\n");
        return;
    }
    ok("Multiboot handshake");
    ok("VGA text driver");

    if (mbi->flags & 0x1) {
        term_set_color(LIGHT_GREEN, BLACK); term_write("[ ok ] ");
        term_set_color(LIGHT_GREY, BLACK);  term_write("Memory detected: ");
        term_write_num((mbi->mem_upper + 1024) / 1024, 10);
        term_write(" MB\n");
    }

    term_set_color(DARK_GREY, BLACK);
    term_write("\nNext up: GDT, IDT, keyboard... (Phase 2)\n");
    term_set_color(WHITE, BLACK);
    term_write("\n> ");
}
