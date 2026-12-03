/* isr.h - CPU exception handling (interrupts 0-31) */
#ifndef ARCH_ISR_H
#define ARCH_ISR_H
#include "arch/idt.h"

void isr_handler(struct registers *r);   /* called from isr_stubs.asm */

#endif
