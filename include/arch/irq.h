/* irq.h - hardware interrupts (IRQ 0-15) */
#ifndef ARCH_IRQ_H
#define ARCH_IRQ_H
#include "arch/idt.h"

#define IRQ_TIMER    0
#define IRQ_KEYBOARD 1

typedef void (*irq_handler_t)(struct registers *r);

void irq_init(void);                                  /* remap PIC + fill IDT 32-47 */
void irq_install_handler(int irq, irq_handler_t h);   /* irq = 0..15 */
void irq_uninstall_handler(int irq);
void irq_handler(struct registers *r);                /* called from irq_stubs.asm */

static inline void interrupts_enable(void)  { __asm__ volatile ("sti"); }
static inline void interrupts_disable(void) { __asm__ volatile ("cli"); }

/* Turn interrupts off and return the old state, so it can be put back
 * exactly as it was (works even when nested). */
static inline uint32_t irq_save(void) {
    uint32_t flags;
    __asm__ volatile ("pushf; pop %0; cli" : "=r"(flags) : : "memory");
    return flags;
}
static inline void irq_restore(uint32_t flags) {
    if (flags & 0x200) __asm__ volatile ("sti" : : : "memory");   /* bit 9 = IF */
}

#endif
