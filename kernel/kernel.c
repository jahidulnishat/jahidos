/* kernel.c - JahidOS kernel (Phase 3: IDT + exceptions)
 * No libc here: every function we use, we write ourselves.
 */
#include <stdint.h>
#include "terminal.h"
#include "serial.h"
#include "gdt.h"
#include "idt.h"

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

/* Deliberately crash, to test the panic screen.
 * Build with:  make clean && make run TEST=DIVZERO   (or TEST=UD2) */
static void run_crash_test(void) {
#if defined(TEST_DIVZERO)
    term_write("\nTest: dividing by zero in 3... 2... 1...\n");
    volatile int a = 42, b = 0;
    volatile int c = a / b;
    (void)c;
#elif defined(TEST_UD2)
    term_write("\nTest: executing an invalid instruction...\n");
    __asm__ volatile ("ud2");
#endif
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
    term_write("JahidOS v0.3 - booting...\n\n");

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

    idt_init();
    ok("IDT loaded (32 exception handlers)");

    if (mbi->flags & 0x1) {
        term_set_color(LIGHT_GREEN, BLACK); term_write("[ ok ] ");
        term_set_color(LIGHT_GREY, BLACK);  term_write("Memory detected: ");
        term_write_num((mbi->mem_upper + 1024) / 1024, 10);
        term_write(" MB\n");
        serial_write("[ ok ] Memory detected\n");
    }

    run_crash_test();

    term_set_color(DARK_GREY, BLACK);
    term_write("\nNext up: PIC, timer and keyboard (Phase 4)\n");
    term_set_color(WHITE, BLACK);
    term_write("\n> ");
}
