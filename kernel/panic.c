/* panic.c - the red KERNEL PANIC screen.
 * Something went so wrong that we cannot continue: show what happened
 * (on screen AND in the serial log), then stop the CPU forever.
 */
#include "kernel/panic.h"
#include "drivers/vga.h"
#include "drivers/gfx.h"
#include "lib/kprintf.h"

static __attribute__((noreturn)) void halt_forever(void) {
    for (;;) __asm__ volatile ("cli; hlt");
}

static void panic_header(const char *title, const char *detail) {
    __asm__ volatile ("cli");                  /* no more interrupts: nothing may draw over us */
    console_panic();                           /* never wait for the console lock now */
    if (gfx_active()) gfx_leave();             /* a program was drawing: show the text screen */
    vga_status_bar_off();                      /* use the whole screen */
    klog("\n!!! KERNEL PANIC: %s\n", detail);
    vga_set_color(WHITE, RED);
    vga_clear();
    kprintf("\n  *** KERNEL PANIC ***\n\n");
    vga_set_color(YELLOW, RED);
    kprintf("  %s%s\n\n", title, detail);
}

/* Print "NAME=0x........" on screen and in the serial log */
static void reg(const char *name, uint32_t val) {
    kprintf("%s=0x%08X   ", name, val);
    klog("%s=0x%08X  ", name, val);
}

static void reg_row(const char *n1, uint32_t v1, const char *n2, uint32_t v2,
                    const char *n3, uint32_t v3) {
    kprintf("  ");
    reg(n1, v1); reg(n2, v2); reg(n3, v3);
    kprintf("\n"); klog("\n");
}

void panic_exception(struct registers *r, const char *name) {
    char title[24];
    ksnprintf(title, sizeof title, "Exception %u: ", r->int_no);
    panic_header(title, name);

    vga_set_color(WHITE, RED);
    reg_row("EIP", r->eip, "CS ", r->cs,  "ERR", r->err_code);
    reg_row("EAX", r->eax, "EBX", r->ebx, "ECX", r->ecx);
    reg_row("EDX", r->edx, "ESI", r->esi, "EDI", r->edi);
    reg_row("EBP", r->ebp, "ESP", r->esp, "EFL", r->eflags);

    if (r->int_no == 14) {                     /* page fault: CR2 holds the bad address */
        uint32_t cr2;
        __asm__ volatile ("mov %%cr2, %0" : "=r"(cr2));
        vga_set_color(YELLOW, RED);
        kprintf("\n  Fault address CR2=0x%08X: %s, %s, %s mode\n", cr2,
                r->err_code & 1 ? "protection violation" : "page not present",
                r->err_code & 2 ? "write" : "read",
                r->err_code & 4 ? "user" : "kernel");
        klog("CR2=0x%08X\n", cr2);
        if (cr2 < 0x1000) kprintf("  This looks like a NULL pointer!\n");
    }

    vga_set_color(LIGHT_GREY, RED);
    kprintf("\n  EIP is the address of the instruction that crashed.\n");
    kprintf("  Find it with:  addr2line -e build/jahidos.bin <EIP>\n\n");
    kprintf("  System halted.");
    klog("System halted.\n");
    halt_forever();
}

void panic(const char *msg) {
    panic_header("", msg);
    vga_set_color(LIGHT_GREY, RED);
    kprintf("  System halted.");
    klog("System halted.\n");
    halt_forever();
}
