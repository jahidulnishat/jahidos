/* gdt.h - Global Descriptor Table */
#ifndef ARCH_GDT_H
#define ARCH_GDT_H

/* Segment selectors (byte offset of each entry in the table) */
#define KERNEL_CODE_SEG 0x08
#define KERNEL_DATA_SEG 0x10
#define USER_CODE_SEG   0x18
#define USER_DATA_SEG   0x20
#define TSS_SEG         0x28

/* Selectors used from ring 3 have the low 2 bits ("RPL") set to 3 */
#define USER_CODE_SEL   (USER_CODE_SEG | 3)   /* 0x1B */
#define USER_DATA_SEL   (USER_DATA_SEG | 3)   /* 0x23 */

#include <stdint.h>

void gdt_init(void);
void gdt_load(void);       /* load the table on another CPU */
void gdt_set_tss(uint32_t base, uint32_t limit);   /* fills entry 5 (used by tss.c) */

#endif
