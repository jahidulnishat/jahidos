/* gdt.h - Global Descriptor Table */
#ifndef ARCH_GDT_H
#define ARCH_GDT_H

/* Segment selectors (byte offset of each entry in the table) */
#define KERNEL_CODE_SEG 0x08
#define KERNEL_DATA_SEG 0x10
#define USER_CODE_SEG   0x18
#define USER_DATA_SEG   0x20

void gdt_init(void);

#endif
