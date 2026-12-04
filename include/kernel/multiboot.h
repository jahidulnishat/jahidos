/* multiboot.h - the info block GRUB hands to kernel_main (Multiboot 1) */
#ifndef KERNEL_MULTIBOOT_H
#define KERNEL_MULTIBOOT_H
#include <stdint.h>

#define MULTIBOOT_MAGIC     0x2BADB002
#define MB_FLAG_MEM         (1 << 0)   /* mem_lower / mem_upper valid */
#define MB_FLAG_MODS        (1 << 3)   /* mods_* fields valid         */
#define MB_FLAG_MMAP        (1 << 6)   /* mmap_* fields valid         */

struct multiboot_info {
    uint32_t flags;
    uint32_t mem_lower;        /* KB below 1 MB */
    uint32_t mem_upper;        /* KB above 1 MB */
    uint32_t boot_device;
    uint32_t cmdline;
    uint32_t mods_count, mods_addr;
    uint32_t syms[4];
    uint32_t mmap_length;      /* bytes in the memory map */
    uint32_t mmap_addr;        /* address of the first entry */
} __attribute__((packed));

/* One module (file) that GRUB loaded into memory for us */
struct multiboot_module {
    uint32_t start, end;       /* where it is in physical memory */
    uint32_t cmdline;          /* the text after the file name in grub.cfg */
    uint32_t reserved;
} __attribute__((packed));

/* One memory map entry. `size` does NOT count itself. */
struct multiboot_mmap_entry {
    uint32_t size;
    uint64_t addr;
    uint64_t len;
    uint32_t type;             /* 1 = usable RAM, anything else = reserved */
} __attribute__((packed));

#endif
