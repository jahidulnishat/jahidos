/* paging.c - x86 paging: one shared kernel map + one address space per process.
 *
 * With paging on, every memory address goes through two tables:
 *   page directory (1024 entries) -> page table (1024 entries) -> 4 KB frame
 * so one page table covers 4 MB and the directory covers 4 GB.
 *
 * Kernel space, 0 - 1 GB: "identity mapped" (virtual X -> physical X), so
 * the kernel can reach every frame of RAM directly. Page 0 is left
 * unmapped: a NULL pointer causes a page fault. These page tables are
 * built once at boot and SHARED by every address space: each process's
 * page directory points to the very same kernel tables.
 *
 * User space, 1 GB - 3 GB: private to each process. Two processes can use
 * the same virtual address and get different physical frames, so they
 * cannot see or damage each other's memory.
 *
 * A page is usable from ring 3 only if its page table entry has the USER
 * bit. Kernel pages never have it (except the old .user section that
 * holds the built-in programs).
 */
#include "arch/paging.h"
#include "mm/pmm.h"
#include "lib/string.h"
#include "kernel/panic.h"
#include "arch/irq.h"

#define ENTRIES      1024
#define TABLE_SPAN   (ENTRIES * PAGE_SIZE)          /* 4 MB per page table */
#define KERNEL_PDES  (int)(USER_SPACE_START >> 22)     /* directory entries 0..255 = kernel */
#define USER_PDE_END (int)(USER_SPACE_END >> 22)       /* entries 256..767 = user space */

extern char user_start[], user_end[];             /* from boot/linker.ld */

static uint32_t *kernel_dir;
static uint32_t mapped, tables;
static int enabled;

/* A zeroed frame for a directory or table. Every frame is below 1 GB, so
 * the kernel can always write it through the identity map. */
static uint32_t *new_table(void) {
    uint32_t *t = (uint32_t *)pmm_alloc_frame();
    if (t) memset(t, 0, PAGE_SIZE);
    return t;
}

static inline void load_cr3(uint32_t *dir) {
    __asm__ volatile ("mov %0, %%cr3" : : "r"(dir) : "memory");
}

void paging_init(void) {
    /* Never hand out frames the kernel cannot reach through the identity map */
    pmm_limit(USER_SPACE_START);

    kernel_dir = new_table();
    if (!kernel_dir) panic("paging: out of memory");

    uint32_t end = (pmm_highest_address() + TABLE_SPAN - 1) & ~(TABLE_SPAN - 1);
    for (uint32_t addr = 0; addr < end; addr += PAGE_SIZE) {
        uint32_t di = addr >> 22, ti = (addr >> 12) & 0x3FF;
        if (!(kernel_dir[di] & PAGE_PRESENT)) {
            uint32_t *t = new_table();
            if (!t) panic("paging: out of memory for page tables");
            /* USER in the directory entry: the table entries alone decide */
            kernel_dir[di] = (uint32_t)t | PAGE_PRESENT | PAGE_WRITE | PAGE_USER;
            tables++;
        }
        uint32_t *table = (uint32_t *)(kernel_dir[di] & ~0xFFF);
        if (addr != 0)                              /* page 0 stays unmapped: NULL trap */
            table[ti] = addr | PAGE_PRESENT | PAGE_WRITE;
    }
    mapped = end;
    paging_set_user((uint32_t)user_start, user_end - user_start, 1);

    /* CR3 = page directory, then set the PG bit (31) in CR0 */
    load_cr3(kernel_dir);
    uint32_t cr0;
    __asm__ volatile ("mov %%cr0, %0" : "=r"(cr0));
    cr0 |= 0x80000000;
    __asm__ volatile ("mov %0, %%cr0" : : "r"(cr0));
    enabled = 1;
}

int       paging_enabled(void)          { return enabled; }
uint32_t  paging_mapped_bytes(void)     { return mapped; }
uint32_t *paging_kernel_directory(void) { return kernel_dir; }
uint32_t  paging_tables(void)           { return tables; }

uint32_t *paging_current_directory(void) {
    uint32_t cr3;
    __asm__ volatile ("mov %%cr3, %0" : "=r"(cr3));
    return (uint32_t *)(cr3 & ~0xFFF);
}

void paging_switch(uint32_t *dir) {
    if (dir != paging_current_directory()) load_cr3(dir);
}

/* Page table entry for `addr` in `dir`, or NULL if no table covers it */
static uint32_t *pte(uint32_t *dir, uint32_t addr) {
    uint32_t pde = dir[addr >> 22];
    if (!(pde & PAGE_PRESENT)) return 0;
    return &((uint32_t *)(pde & ~0xFFF))[(addr >> 12) & 0x3FF];
}

void paging_set_user(uint32_t addr, uint32_t size, int user) {
    for (uint32_t a = addr & ~0xFFF; a < addr + size; a += PAGE_SIZE) {
        uint32_t *e = pte(kernel_dir, a);
        if (!e || !(*e & PAGE_PRESENT)) continue;
        if (user) *e |= PAGE_USER; else *e &= ~PAGE_USER;
        if (enabled) __asm__ volatile ("invlpg (%0)" : : "r"(a) : "memory");   /* forget the old entry */
    }
}

/* ---------------- address spaces for processes ---------------- */

uint32_t *paging_new_directory(void) {
    uint32_t *dir = new_table();
    if (!dir) return 0;
    for (int i = 0; i < KERNEL_PDES; i++) dir[i] = kernel_dir[i];   /* share the kernel */
    return dir;
}

int paging_map(uint32_t *dir, uint32_t virt, uint32_t phys, uint32_t flags) {
    if (virt < USER_SPACE_START || virt >= USER_SPACE_END) return -1;  /* user space only */
    uint32_t di = virt >> 22;
    if (!(dir[di] & PAGE_PRESENT)) {
        uint32_t *t = new_table();
        if (!t) return -1;
        dir[di] = (uint32_t)t | PAGE_PRESENT | PAGE_WRITE | PAGE_USER;
    }
    uint32_t *table = (uint32_t *)(dir[di] & ~0xFFF);
    table[(virt >> 12) & 0x3FF] = (phys & ~0xFFF) | (flags & 0xFFF) | PAGE_PRESENT;
    if (dir == paging_current_directory())
        __asm__ volatile ("invlpg (%0)" : : "r"(virt) : "memory");
    return 0;
}

uint32_t paging_alloc_user(uint32_t *dir, uint32_t virt, uint32_t size, uint32_t flags) {
    for (uint32_t a = virt & ~0xFFF; a < virt + size; a += PAGE_SIZE) {
        uint32_t *e = pte(dir, a);
        if (e && (*e & PAGE_PRESENT)) continue;     /* already there */
        uint32_t frame = pmm_alloc_frame();
        if (!frame) return 0;
        memset((void *)frame, 0, PAGE_SIZE);        /* never leak old data to a process */
        if (paging_map(dir, a, frame, flags) < 0) { pmm_free_frame(frame); return 0; }
    }
    return virt;
}

uint32_t paging_virt_to_phys(uint32_t *dir, uint32_t virt) {
    uint32_t *e = pte(dir, virt);
    if (!e || !(*e & PAGE_PRESENT)) return 0;
    return (*e & ~0xFFF) | (virt & 0xFFF);
}

void paging_destroy_directory(uint32_t *dir) {
    if (!dir || dir == kernel_dir) return;
    if (dir == paging_current_directory()) panic("paging: destroying the active address space");
    for (int di = KERNEL_PDES; di < USER_PDE_END; di++) {   /* user part only: kernel is shared */
        if (!(dir[di] & PAGE_PRESENT)) continue;
        uint32_t *table = (uint32_t *)(dir[di] & ~0xFFF);
        for (int ti = 0; ti < ENTRIES; ti++)
            if (table[ti] & PAGE_PRESENT) pmm_free_frame(table[ti] & ~0xFFF);
        pmm_free_frame((uint32_t)table);
    }
    pmm_free_frame((uint32_t)dir);
}

int paging_user_can_access(uint32_t addr, uint32_t size) {
    if (size == 0) return 1;
    if (addr + size < addr) return 0;                       /* wraps around 4 GB */
    uint32_t *dir = paging_current_directory();
    for (uint32_t a = addr & ~0xFFF; a < addr + size; a += PAGE_SIZE) {
        uint32_t *e = pte(dir, a);
        if (!e || (*e & (PAGE_PRESENT | PAGE_USER)) != (PAGE_PRESENT | PAGE_USER)) return 0;
        if (a + PAGE_SIZE < a) break;                       /* last page of memory */
    }
    return 1;
}
