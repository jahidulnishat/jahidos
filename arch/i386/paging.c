/* paging.c - x86 paging: one shared kernel map + one address space per process.
 *
 * With paging on, every memory address goes through two tables:
 *   page directory (1024 entries) -> page table (1024 entries) -> 4 KB frame
 * so one page table covers 4 MB and the directory covers 4 GB.
 *
 * The layout is in arch/memlayout.h. The kernel lives in the "higher
 * half": from 0xC0000000 up, ALL physical RAM is mapped (virtual =
 * physical + 0xC0000000), so the kernel reaches any frame with P2V().
 * These page tables are built once at boot and SHARED by every address
 * space: each process's page directory points to the very same kernel
 * tables. Below 0xC0000000 everything belongs to the process. The first
 * 4 MB are never mapped, so NULL pointers fault - in the kernel too.
 *
 * Page tables hold PHYSICAL addresses; this file keeps VIRTUAL pointers
 * to directories and tables and converts with P2V / V2P.
 *
 * A page is usable from ring 3 only if BOTH its directory entry and its
 * table entry have the USER bit. Kernel entries never have it, so ring 3
 * cannot touch a single byte of kernel memory.
 */
#include "arch/paging.h"
#include "mm/pmm.h"
#include "lib/string.h"
#include "kernel/panic.h"
#include "arch/irq.h"

#define ENTRIES      1024
#define TABLE_SPAN   (ENTRIES * PAGE_SIZE)            /* 4 MB per page table */
#define KERNEL_PDE   (int)(KERNEL_BASE >> 22)         /* entries 768..1023 = kernel */
#define USER_PDE_END KERNEL_PDE                       /* entries 1..767 = user space */

static uint32_t *kernel_dir;
static uint32_t mapped, tables;
static int enabled;
static uint32_t mmio_used;                            /* bytes of the MMIO window handed out */
static int (*lazy_handler)(uint32_t addr);            /* demand paging (process.c) */

/* A zeroed frame for a directory or table, as a kernel pointer */
static uint32_t *new_table(void) {
    uint32_t frame = pmm_alloc_frame();
    if (!frame) return 0;
    uint32_t *t = P2V(frame);
    memset(t, 0, PAGE_SIZE);
    return t;
}

static inline void load_cr3(uint32_t *dir) {
    __asm__ volatile ("mov %0, %%cr3" : : "r"(V2P(dir)) : "memory");
}

/* The table behind a directory entry, as a kernel pointer */
static uint32_t *table_of(uint32_t pde) { return P2V(pde & ~0xFFF); }

void paging_init(void) {
    /* The kernel can only reach RAM that fits in its window */
    pmm_limit(KERNEL_PHYS_MAX);

    kernel_dir = new_table();
    if (!kernel_dir) panic("paging: out of memory");

    /* all RAM at KERNEL_BASE + physical, then empty tables for the MMIO window:
     * every kernel page table exists from now on, so process directories that
     * copy the kernel entries can never miss one */
    uint32_t end = (pmm_highest_address() + TABLE_SPAN - 1) & ~(TABLE_SPAN - 1);
    for (uint32_t di = KERNEL_PDE; di < ENTRIES; di++) {
        uint32_t virt = di << 22;
        int ram = virt - KERNEL_BASE < end;
        int mmio = virt >= MMIO_BASE && virt < MMIO_BASE + MMIO_SIZE;
        if (!ram && !mmio) continue;
        uint32_t *t = new_table();
        if (!t) panic("paging: out of memory for page tables");
        kernel_dir[di] = V2P(t) | PAGE_PRESENT | PAGE_WRITE;   /* kernel only */
        tables++;
        if (ram)
            for (uint32_t ti = 0; ti < ENTRIES; ti++)
                t[ti] = (virt - KERNEL_BASE + ti * PAGE_SIZE) | PAGE_PRESENT | PAGE_WRITE;
    }
    mapped = end;

    /* Paging is already on (boot.asm): just switch to the real directory.
     * The boot directory's low identity mapping is gone after this. */
    load_cr3(kernel_dir);
    enabled = 1;
}

int       paging_enabled(void)          { return enabled; }
uint32_t  paging_mapped_bytes(void)     { return mapped; }
uint32_t *paging_kernel_directory(void) { return kernel_dir; }
uint32_t  paging_tables(void)           { return tables; }

uint32_t *paging_current_directory(void) {
    uint32_t cr3;
    __asm__ volatile ("mov %%cr3, %0" : "=r"(cr3));
    return P2V(cr3 & ~0xFFF);
}

void paging_switch(uint32_t *dir) {
    if (dir != paging_current_directory()) load_cr3(dir);
}

/* Page table entry for `addr` in `dir`, or NULL if no table covers it */
static uint32_t *pte(uint32_t *dir, uint32_t addr) {
    uint32_t pde = dir[addr >> 22];
    if (!(pde & PAGE_PRESENT)) return 0;
    return &table_of(pde)[(addr >> 12) & 0x3FF];
}

/* Map device memory (e.g. a framebuffer) into the kernel's MMIO window.
 * Visible in every address space at once (shared tables). 0 if full. */
void *paging_map_mmio(uint32_t phys, uint32_t size) {
    uint32_t offset = phys & 0xFFF;
    size = (size + offset + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
    if (size > MMIO_SIZE - mmio_used) return 0;
    uint32_t virt = MMIO_BASE + mmio_used;
    for (uint32_t i = 0; i < size; i += PAGE_SIZE) {
        uint32_t *e = pte(kernel_dir, virt + i);
        *e = ((phys & ~0xFFF) + i) | PAGE_PRESENT | PAGE_WRITE | PAGE_NOCACHE;
        __asm__ volatile ("invlpg (%0)" : : "r"(virt + i) : "memory");
    }
    mmio_used += size;
    return (void *)(virt + offset);
}

/* ---------------- address spaces for processes ---------------- */

uint32_t *paging_new_directory(void) {
    uint32_t *dir = new_table();
    if (!dir) return 0;
    for (int i = KERNEL_PDE; i < ENTRIES; i++) dir[i] = kernel_dir[i];   /* share the kernel */
    return dir;
}

int paging_map(uint32_t *dir, uint32_t virt, uint32_t phys, uint32_t flags) {
    if (virt < USER_SPACE_START || virt >= USER_SPACE_END) return -1;  /* user space only */
    uint32_t di = virt >> 22;
    if (!(dir[di] & PAGE_PRESENT)) {
        uint32_t *t = new_table();
        if (!t) return -1;
        dir[di] = V2P(t) | PAGE_PRESENT | PAGE_WRITE | PAGE_USER;
    }
    table_of(dir[di])[(virt >> 12) & 0x3FF] = (phys & ~0xFFF) | (flags & 0xFFF) | PAGE_PRESENT;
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
        memset(P2V(frame), 0, PAGE_SIZE);           /* never leak old data to a process */
        if (paging_map(dir, a, frame, flags) < 0) { pmm_free_frame(frame); return 0; }
    }
    return virt;
}

void paging_unmap_user(uint32_t *dir, uint32_t virt) {
    if (virt < USER_SPACE_START || virt >= USER_SPACE_END) return;
    uint32_t *e = pte(dir, virt);
    if (!e || !(*e & PAGE_PRESENT)) return;
    if (!(*e & PAGE_DEVICE)) pmm_free_frame(*e & ~0xFFF);   /* video memory is not ours to free */
    *e = 0;
    if (dir == paging_current_directory())
        __asm__ volatile ("invlpg (%0)" : : "r"(virt) : "memory");
}

uint32_t paging_virt_to_phys(uint32_t *dir, uint32_t virt) {
    uint32_t *e = pte(dir, virt);
    if (!e || !(*e & PAGE_PRESENT)) return 0;
    return (*e & ~0xFFF) | (virt & 0xFFF);
}

uint32_t paging_user_pages(uint32_t *dir) {
    uint32_t n = 0;
    for (int di = 0; di < USER_PDE_END; di++) {
        if (!(dir[di] & PAGE_PRESENT)) continue;
        uint32_t *table = table_of(dir[di]);
        for (int ti = 0; ti < ENTRIES; ti++)
            if ((table[ti] & (PAGE_PRESENT | PAGE_DEVICE)) == PAGE_PRESENT) n++;
    }
    return n;
}

void paging_destroy_directory(uint32_t *dir) {
    if (!dir || dir == kernel_dir) return;
    if (dir == paging_current_directory()) panic("paging: destroying the active address space");
    for (int di = 0; di < USER_PDE_END; di++) {             /* user part only: kernel is shared */
        if (!(dir[di] & PAGE_PRESENT)) continue;
        uint32_t *table = table_of(dir[di]);
        for (int ti = 0; ti < ENTRIES; ti++)
            if ((table[ti] & (PAGE_PRESENT | PAGE_DEVICE)) == PAGE_PRESENT) pmm_free_frame(table[ti] & ~0xFFF);
        pmm_free_frame(V2P(table));
    }
    pmm_free_frame(V2P(dir));
}

void paging_set_lazy_handler(int (*handler)(uint32_t addr)) { lazy_handler = handler; }

static int user_check(uint32_t addr, uint32_t size, uint32_t need) {
    if (size == 0) return 1;
    if (addr + size < addr) return 0;                       /* wraps around 4 GB */
    uint32_t *dir = paging_current_directory();
    for (uint32_t a = addr & ~0xFFF; a < addr + size; a += PAGE_SIZE) {
        uint32_t *e = pte(dir, a);
        /* not there yet, but allowed (a heap or stack page nobody touched):
         * let the demand pager map it now, as a page fault would */
        if ((!e || !(*e & PAGE_PRESENT)) && lazy_handler && lazy_handler(a)) e = pte(dir, a);
        if (!e || (*e & need) != need) return 0;
        if (a + PAGE_SIZE < a) break;                       /* last page of memory */
    }
    return 1;
}

int paging_user_can_access(uint32_t addr, uint32_t size) {
    return user_check(addr, size, PAGE_PRESENT | PAGE_USER);
}

/* The kernel ignores read-only pages (CR0.WP is off), so before it writes
 * INTO user memory it must check that the program could write there too. */
int paging_user_can_write(uint32_t addr, uint32_t size) {
    return user_check(addr, size, PAGE_PRESENT | PAGE_USER | PAGE_WRITE);
}
