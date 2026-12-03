/* isr.c - what to do when the CPU raises an exception (interrupts 0-31).
 * For now every exception is fatal: we hand it to the panic screen.
 */
#include "arch/isr.h"
#include "kernel/panic.h"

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

void isr_handler(struct registers *r) {
    const char *name = r->int_no < 32 ? exception_names[r->int_no] : "Unknown";
    panic_exception(r, name);
}
