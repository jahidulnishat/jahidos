/* paging.c - x86 paging with an identity map.
 *
 * With paging on, every memory address goes through two tables:
 *   page directory (1024 entries) -> page table (1024 entries) -> 4 KB frame
 * so one page table covers 4 MB and the directory covers 4 GB.
 *
 * We "identity map" all RAM: virtual address X -> physical address X, so
 * the kernel keeps working exactly as before. The one exception is the
 * very first page (0x0 - 0xFFF): it is left unmapped, so using a NULL
 * pointer now causes a page fault instead of silently reading garbage.
 *
 * User mode: a page is usable from ring 3 only if its page table entry
 * has the USER bit. Directory entries all allow user access, so the
 * table entry alone decides. Only the user programs' section (.user in
 * linker.ld) and each process's stack get the USER bit; all kernel
 * memory stays supervisor-only.
 */
#include "arch/paging.h"
#include "mm/pmm.h"
#include "lib/string.h"
#include "kernel/panic.h"

#define PAGE_PRESENT 0x1
#define PAGE_WRITE   0x2
#define PAGE_USER    0x4
#define ENTRIES      1024
#define TABLE_SPAN   (ENTRIES * PAGE_SIZE)          /* 4 MB per page table */

extern char user_start[], user_end[];             /* from boot/linker.ld */

static uint32_t *directory;
static uint32_t mapped, tables;
static int enabled;

/* Get a zeroed 4 KB frame for a table (paging is still off: phys == virt) */
static uint32_t *new_table(void) {
    uint32_t *t = (uint32_t *)pmm_alloc_frame();
    if (!t) panic("paging: out of memory for page tables");
    memset(t, 0, PAGE_SIZE);
    return t;
}

void paging_init(void) {
    directory = new_table();

    /* identity map from 0 up to the end of RAM, rounded up to 4 MB */
    uint32_t end = (pmm_highest_address() + TABLE_SPAN - 1) & ~(TABLE_SPAN - 1);
    if (end == 0) end = 0xFFC00000;                 /* rounded past 4 GB: stop at the last table */

    for (uint32_t addr = 0; addr < end; addr += PAGE_SIZE) {
        uint32_t di = addr >> 22, ti = (addr >> 12) & 0x3FF;
        if (!(directory[di] & PAGE_PRESENT)) {
            directory[di] = (uint32_t)new_table() | PAGE_PRESENT | PAGE_WRITE | PAGE_USER;
            tables++;
        }
        uint32_t *table = (uint32_t *)(directory[di] & ~0xFFF);
        if (addr != 0)                              /* page 0 stays unmapped: NULL trap */
            table[ti] = addr | PAGE_PRESENT | PAGE_WRITE;
    }
    mapped = end;
    paging_set_user((uint32_t)user_start, user_end - user_start, 1);

    /* CR3 = page directory, then set the PG bit (31) in CR0 */
    __asm__ volatile ("mov %0, %%cr3" : : "r"(directory));
    uint32_t cr0;
    __asm__ volatile ("mov %%cr0, %0" : "=r"(cr0));
    cr0 |= 0x80000000;
    __asm__ volatile ("mov %0, %%cr0" : : "r"(cr0));
    enabled = 1;
}

int      paging_enabled(void)      { return enabled; }
uint32_t paging_mapped_bytes(void) { return mapped; }
uint32_t paging_directory(void)    { return (uint32_t)directory; }
uint32_t paging_tables(void)       { return tables; }

/* Page table entry for a virtual address, or NULL if no table covers it */
static uint32_t *pte(uint32_t addr) {
    uint32_t pde = directory[addr >> 22];
    if (!(pde & PAGE_PRESENT)) return 0;
    return &((uint32_t *)(pde & ~0xFFF))[(addr >> 12) & 0x3FF];
}

void paging_set_user(uint32_t addr, uint32_t size, int user) {
    for (uint32_t a = addr & ~0xFFF; a < addr + size; a += PAGE_SIZE) {
        uint32_t *e = pte(a);
        if (!e || !(*e & PAGE_PRESENT)) continue;
        if (user) *e |= PAGE_USER; else *e &= ~PAGE_USER;
        if (enabled) __asm__ volatile ("invlpg (%0)" : : "r"(a) : "memory");   /* forget the old entry */
    }
}

int paging_user_can_access(uint32_t addr, uint32_t size) {
    if (size == 0) return 1;
    if (addr + size < addr) return 0;                       /* wraps around 4 GB */
    for (uint32_t a = addr & ~0xFFF; a < addr + size; a += PAGE_SIZE) {
        uint32_t *e = pte(a);
        if (!e || (*e & (PAGE_PRESENT | PAGE_USER)) != (PAGE_PRESENT | PAGE_USER)) return 0;
        if (a + PAGE_SIZE < a) break;                       /* last page of memory */
    }
    return 1;
}
