/* tss.h - Task State Segment: where the CPU finds the kernel stack */
#ifndef ARCH_TSS_H
#define ARCH_TSS_H
#include <stdint.h>

void tss_init(void);                       /* call after gdt_init */
void tss_set_kernel_stack(uint32_t esp0);  /* stack to use when ring 3 is interrupted */

#endif
