/* idt.h - Interrupt Descriptor Table */
#ifndef ARCH_IDT_H
#define ARCH_IDT_H
#include <stdint.h>

/* CPU state saved by arch/i386/isr_stubs.asm before calling C.
 * Order must match the push order in isr_common exactly. */
struct registers {
    uint32_t ds;                                      /* pushed by us        */
    uint32_t edi, esi, ebp, esp, ebx, edx, ecx, eax;  /* pushed by pusha     */
    uint32_t int_no, err_code;                        /* pushed by our stub  */
    uint32_t eip, cs, eflags;                         /* pushed by the CPU   */
    uint32_t useresp, ss;                             /* only from ring 3!   */
};

void idt_init(void);
void idt_load(void);       /* load the table on another CPU */
void idt_set_gate(uint8_t num, uint32_t handler, uint16_t selector, uint8_t flags);

#endif
