/* isr.c - what to do when the CPU raises an exception.
 * For now every exception is fatal: show a panic screen and halt.
 */
#include "idt.h"
#include "terminal.h"
#include "serial.h"

static const char *exception_names[32] = {
    "Divide by zero",            "Debug",
    "Non-maskable interrupt",    "Breakpoint",
    "Overflow",                  "Bound range exceeded",
    "Invalid opcode",            "Device not available",
    "Double fault",              "Coprocessor segment overrun",
    "Invalid TSS",               "Segment not present",
    "Stack-segment fault",       "General protection fault",
    "Page fault",                "Reserved",
    "x87 floating-point error",  "Alignment check",
    "Machine check",             "SIMD floating-point error",
    "Virtualization exception",  "Control protection exception",
    "Reserved", "Reserved", "Reserved", "Reserved", "Reserved", "Reserved",
    "Hypervisor injection",      "VMM communication",
    "Security exception",        "Reserved"
};

/* Print "NAME=0x........" on screen and in the serial log */
static void reg(const char *name, uint32_t val) {
    term_write(name); term_write("="); term_write_hex(val); term_write("   ");
    serial_write(name); serial_write("="); serial_write_hex(val); serial_write("  ");
}

void isr_handler(struct registers *r) {
    const char *name = r->int_no < 32 ? exception_names[r->int_no] : "Unknown";

    /* Serial log first: survives even if the screen is broken */
    serial_write("\n!!! KERNEL PANIC: ");
    serial_write(name);
    serial_write("\n");

    term_set_color(WHITE, RED);
    term_clear();
    term_write("\n  *** KERNEL PANIC ***\n\n");
    term_set_color(YELLOW, RED);
    term_write("  Exception ");
    term_write_num(r->int_no, 10);
    term_write(": ");
    term_write(name);
    term_write("\n\n");

    term_set_color(WHITE, RED);
    term_write("  "); reg("EIP", r->eip); reg("CS ", r->cs); reg("ERR", r->err_code); term_write("\n");
    serial_write("\n");
    term_write("  "); reg("EAX", r->eax); reg("EBX", r->ebx); reg("ECX", r->ecx); term_write("\n");
    serial_write("\n");
    term_write("  "); reg("EDX", r->edx); reg("ESI", r->esi); reg("EDI", r->edi); term_write("\n");
    serial_write("\n");
    term_write("  "); reg("EBP", r->ebp); reg("ESP", r->esp); reg("EFL", r->eflags); term_write("\n");
    serial_write("\n");

    term_set_color(LIGHT_GREY, RED);
    term_write("\n  EIP is the address of the instruction that crashed.\n");
    term_write("  Find it with:  addr2line -e build/jahidos.bin <EIP>\n\n");
    term_write("  System halted.");
    serial_write("System halted.\n");

    /* Stop forever: disable interrupts and halt the CPU */
    for (;;) __asm__ volatile ("cli; hlt");
}
