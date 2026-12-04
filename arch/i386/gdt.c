/* gdt.c - set up the Global Descriptor Table.
 *
 * The GDT tells the CPU which memory "segments" exist and who may use them.
 * We use the "flat model": every segment covers all 4 GB, so segments do
 * nothing fancy. Their only job is to mark code vs data and kernel (ring 0)
 * vs user (ring 3). Real memory protection comes later with paging.
 */
#include <stdint.h>
#include "arch/gdt.h"

struct gdt_entry {
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t  base_mid;
    uint8_t  access;       /* present, ring level, code/data, readable/writable */
    uint8_t  granularity;  /* 4 KB units, 32-bit mode, top bits of limit */
    uint8_t  base_high;
} __attribute__((packed));

struct gdt_ptr {
    uint16_t limit;        /* size of table - 1 */
    uint32_t base;         /* address of table  */
} __attribute__((packed));

static struct gdt_entry gdt[6];          /* null, 4 segments, TSS */
static struct gdt_ptr   gp;

extern void gdt_flush(uint32_t gdt_ptr_addr);   /* in boot/gdt_flush.asm */

static void set_entry(int i, uint32_t base, uint32_t limit, uint8_t access, uint8_t gran) {
    gdt[i].base_low    = base & 0xFFFF;
    gdt[i].base_mid    = (base >> 16) & 0xFF;
    gdt[i].base_high   = (base >> 24) & 0xFF;
    gdt[i].limit_low   = limit & 0xFFFF;
    gdt[i].granularity = ((limit >> 16) & 0x0F) | (gran & 0xF0);
    gdt[i].access      = access;
}

void gdt_init(void) {
    gp.limit = sizeof(gdt) - 1;
    gp.base  = (uint32_t)&gdt;

    set_entry(0, 0, 0,          0x00, 0x00);   /* null descriptor (required)  */
    set_entry(1, 0, 0xFFFFFFFF, 0x9A, 0xCF);   /* kernel code: ring 0, exec   */
    set_entry(2, 0, 0xFFFFFFFF, 0x92, 0xCF);   /* kernel data: ring 0, rw     */
    set_entry(3, 0, 0xFFFFFFFF, 0xFA, 0xCF);   /* user code:   ring 3, exec   */
    set_entry(4, 0, 0xFFFFFFFF, 0xF2, 0xCF);   /* user data:   ring 3, rw     */
    set_entry(5, 0, 0,          0x00, 0x00);   /* TSS: filled in by tss_init  */

    gdt_flush((uint32_t)&gp);
}

/* another CPU: load the same table (it has no TSS of its own: it never runs ring 3) */
void gdt_load(void) { gdt_flush((uint32_t)&gp); }

/* Entry 5 describes the Task State Segment: 0x89 = present, ring 0,
 * "32-bit TSS (available)". Byte granularity, so limit = size - 1. */
void gdt_set_tss(uint32_t base, uint32_t limit) {
    set_entry(5, base, limit, 0x89, 0x00);
}
