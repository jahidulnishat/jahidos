/* idt.c - set up the Interrupt Descriptor Table.
 *
 * The IDT is a table of 256 entries. Entry N says:
 * "when interrupt N happens, jump to THIS function".
 *   0-31   : CPU exceptions (divide by zero, page fault, ...)
 *   32-47  : hardware IRQs (timer, keyboard) -> Phase 4
 *   48-255 : free (system calls later)
 */
#include "arch/idt.h"
#include "arch/gdt.h"

struct idt_entry {
    uint16_t base_low;    /* handler address, low 16 bits  */
    uint16_t selector;    /* code segment to run it in     */
    uint8_t  zero;
    uint8_t  flags;       /* present, ring, gate type      */
    uint16_t base_high;   /* handler address, high 16 bits */
} __attribute__((packed));

struct idt_ptr {
    uint16_t limit;
    uint32_t base;
} __attribute__((packed));

static struct idt_entry idt[256];
static struct idt_ptr   ip;

extern uint32_t isr_stub_table[32];
extern void isr128(void);             /* int 0x80, system calls */   /* addresses of isr0..isr31 in arch/i386/isr_stubs.asm */

void idt_set_gate(uint8_t num, uint32_t handler, uint16_t selector, uint8_t flags) {
    idt[num].base_low  = handler & 0xFFFF;
    idt[num].base_high = (handler >> 16) & 0xFFFF;
    idt[num].selector  = selector;
    idt[num].zero      = 0;
    idt[num].flags     = flags;
}

void idt_init(void) {
    ip.limit = sizeof(idt) - 1;
    ip.base  = (uint32_t)&idt;

    /* 0x8E = present, ring 0, 32-bit interrupt gate */
    for (int i = 0; i < 32; i++)
        idt_set_gate(i, isr_stub_table[i], KERNEL_CODE_SEG, 0x8E);

    /* 0xEE = present, ring 3 MAY call it (DPL 3), interrupt gate.
     * Every other gate is DPL 0: `int N` from user mode -> GP fault. */
    idt_set_gate(0x80, (uint32_t)isr128, KERNEL_CODE_SEG, 0xEE);

    __asm__ volatile ("lidt %0" : : "m"(ip));
}

void idt_load(void) { __asm__ volatile ("lidt %0" : : "m"(ip)); }   /* another CPU */
