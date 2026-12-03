/* idt.h - Interrupt Descriptor Table */
#ifndef IDT_H
#define IDT_H
#include <stdint.h>

/* CPU state saved by boot/isr.asm before calling C.
 * Order must match the push order in isr_common exactly. */
struct registers {
    uint32_t ds;                                      /* pushed by us        */
    uint32_t edi, esi, ebp, esp, ebx, edx, ecx, eax;  /* pushed by pusha     */
    uint32_t int_no, err_code;                        /* pushed by our stub  */
    uint32_t eip, cs, eflags;                         /* pushed by the CPU   */
};

void idt_init(void);
void idt_set_gate(uint8_t num, uint32_t handler, uint16_t selector, uint8_t flags);

#endif
