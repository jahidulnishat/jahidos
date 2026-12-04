/* isr.c - what to do when the CPU raises an exception (interrupts 0-31).
 * In the kernel every exception is fatal: we show the panic screen.
 * In a user program (ring 3) it only kills that process.
 * Interrupt 0x80 is not an error: it is a system call.
 */
#include "arch/isr.h"
#include "kernel/panic.h"
#include "kernel/process.h"
#include "kernel/syscall.h"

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
    if (r->int_no == 0x80) { syscall_handler(r); process_check_kill(r); return; }

    /* Page fault in ring 3 on a heap/stack page that is simply not there yet:
     * map it and return - the CPU retries the instruction (demand paging).
     * err_code bit 0 = 0 means "not present" (not a protection violation). */
    if (r->int_no == 14 && (r->cs & 3) == 3 && !(r->err_code & 1)) {
        uint32_t cr2;
        __asm__ volatile ("mov %%cr2, %0" : "=r"(cr2));
        if (process_page_fault(cr2)) { process_check_kill(r); return; }
    }

    const char *name = r->int_no < 32 ? exception_names[r->int_no] : "Unknown";
    /* A user program (ring 3) crashed: kill only that process, not the OS */
    if ((r->cs & 3) == 3) process_crash(r, name);
    panic_exception(r, name);
}
