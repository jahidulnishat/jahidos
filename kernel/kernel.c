/* kernel.c - JahidOS kernel entry point.
 * kernel_main() only brings the machine up, one subsystem at a time,
 * in the right order. The real work lives in the other folders.
 */
#include <stdint.h>
#include "kernel/multiboot.h"
#include "kernel/version.h"
#include "drivers/vga.h"
#include "drivers/serial.h"
#include "arch/gdt.h"
#include "arch/idt.h"
#include "arch/irq.h"
#include "drivers/timer.h"
#include "drivers/keyboard.h"
#include "lib/kprintf.h"

/* Print a status line on screen AND in the serial log */
static void ok(const char *msg) {
    vga_set_color(LIGHT_GREEN, BLACK); kprintf("[ ok ] ");
    vga_set_color(LIGHT_GREY, BLACK);  kprintf("%s\n", msg);
    klog("[ ok ] %s\n", msg);
}

static void fail(const char *msg) {
    vga_set_color(LIGHT_RED, BLACK);   kprintf("[fail] ");
    vga_set_color(LIGHT_GREY, BLACK);  kprintf("%s\n", msg);
    klog("[fail] %s\n", msg);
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
    kprintf("\nTest: dividing by zero in 3... 2... 1...\n");
    volatile int a = 42, b = 0;
    volatile int c = a / b;
    (void)c;
#elif defined(TEST_UD2)
    kprintf("\nTest: executing an invalid instruction...\n");
    __asm__ volatile ("ud2");
#endif
}

static void banner(void) {
    vga_set_color(LIGHT_CYAN, BLACK);
    kprintf("     _       _     _     _  ___  ____  \n");
    kprintf("    | | __ _| |__ (_) __| |/ _ \\/ ___| \n");
    kprintf(" _  | |/ _` | '_ \\| |/ _` | | | \\___ \\ \n");
    kprintf("| |_| | (_| | | | | | (_| | |_| |___) |\n");
    kprintf(" \\___/ \\__,_|_| |_|_|\\__,_|\\___/|____/ \n\n");
    vga_set_color(YELLOW, BLACK);
    kprintf("JahidOS v%s - booting...\n\n", JAHIDOS_VERSION);
}

/* ---------- Entry point (called from boot/boot.asm) ---------- */
void kernel_main(uint32_t magic, struct multiboot_info *mbi) {
    vga_set_color(LIGHT_GREY, BLACK);
    vga_clear();
    vga_status_bar("JahidOS v" JAHIDOS_VERSION);
    int serial_ok = (serial_init() == 0);
    klog("\n=== JahidOS v%s serial log ===\n", JAHIDOS_VERSION);

    banner();

    if (magic != MULTIBOOT_MAGIC) {
        vga_set_color(WHITE, RED);
        kprintf("PANIC: not loaded by a Multiboot bootloader!\n");
        return;
    }
    ok("Multiboot handshake");
    ok("VGA text driver");
    if (serial_ok) ok("Serial debug port (COM1)");
    else           fail("Serial debug port (COM1)");

    gdt_init();
    ok("GDT loaded");
    klog("       CS = 0x%08X (expect 0x08)\n", read_cs());

    idt_init();
    ok("IDT loaded (32 exception handlers)");

    irq_init();
    ok("PIC remapped (IRQ 0-15 -> interrupts 32-47)");
    timer_init();
    ok("PIT timer at 100 Hz");
    keyboard_init();
    ok("PS/2 keyboard");
    interrupts_enable();
    ok("Interrupts enabled");

    if (mbi->flags & MB_FLAG_MEM) {
        vga_set_color(LIGHT_GREEN, BLACK); kprintf("[ ok ] ");
        vga_set_color(LIGHT_GREY, BLACK);
        kprintf("Memory detected: %u MB\n", (mbi->mem_upper + 1024) / 1024);
        klog("[ ok ] Memory detected\n");
    }

    run_crash_test();

    /* Phase 4 demo: echo every key we get (the shell comes in Phase 5) */
    vga_set_color(WHITE, BLACK);
    kprintf("\nType something (arrows show as [UP] [DOWN] ...):\n> ");
    for (;;) {
        int c = kbd_getchar();
        klog("key %d\n", c);
        switch (c) {
        case KEY_UP:    kprintf("[UP]");    break;
        case KEY_DOWN:  kprintf("[DOWN]");  break;
        case KEY_LEFT:  kprintf("[LEFT]");  break;
        case KEY_RIGHT: kprintf("[RIGHT]"); break;
        case KEY_ESC:   kprintf("[ESC]");   break;
        case '\n':      kprintf("\n> ");    break;
        default:        vga_putc((char)c);
        }
    }
}
