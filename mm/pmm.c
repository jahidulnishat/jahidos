/* pmm.c - physical page frame allocator (bitmap).
 *
 * RAM is cut into 4 KB "frames". One bit per frame says used (1) or
 * free (0). 4 GB / 4 KB = 1M frames -> a 128 KB bitmap covers everything.
 *
 * Start: mark ALL frames used. Then free only the frames the BIOS memory
 * map (from GRUB) calls "usable". Then mark used again what we must not
 * touch: the first 1 MB (BIOS data, VGA memory, GRUB's info) and the
 * kernel itself (code, data, stack, and this bitmap).
 */
#include "mm/pmm.h"
#include "arch/memlayout.h"
#include "lib/string.h"
#include "lib/kprintf.h"
#include "arch/irq.h"

#define MAX_FRAMES   (0x100000)              /* 4 GB / 4 KB */
#define MAX_MAP      32

extern char kernel_start[], kernel_end[];    /* from boot/linker.ld */

static uint32_t bitmap[MAX_FRAMES / 32];
static uint32_t total_frames;                /* usable frames (from the map)  */
static uint32_t used_frames;                 /* usable frames now allocated   */
static uint32_t highest;                     /* end of highest usable region  */
static uint32_t next_hint;                   /* where to start searching      */

/* A copy of the memory map, for `mem map` */
static struct { uint64_t addr, len; uint32_t type; } map[MAX_MAP];
static int map_count;

static inline int  test(uint32_t f)  { return bitmap[f / 32] &  (1u << (f % 32)); }
static inline void set(uint32_t f)   {        bitmap[f / 32] |= (1u << (f % 32)); }
static inline void clear(uint32_t f) {        bitmap[f / 32] &= ~(1u << (f % 32)); }

/* Mark frames covering [start, end) as used. Counts only usable frames. */
void pmm_reserve(uint32_t start, uint32_t end) {
    for (uint32_t f = start / PAGE_SIZE; f < (end + PAGE_SIZE - 1) / PAGE_SIZE && f < MAX_FRAMES; f++)
        if (!test(f)) { set(f); used_frames++; }
}

void pmm_init(struct multiboot_info *mbi) {
    memset(bitmap, 0xFF, sizeof bitmap);     /* everything used until proven usable */

    if (mbi->flags & MB_FLAG_MMAP) {
        uint32_t p = (uint32_t)P2V(mbi->mmap_addr);           /* GRUB gives physical addresses */
        while (p < (uint32_t)P2V(mbi->mmap_addr) + mbi->mmap_length) {
            struct multiboot_mmap_entry *e = (struct multiboot_mmap_entry *)p;
            if (map_count < MAX_MAP) {
                map[map_count].addr = e->addr; map[map_count].len = e->len;
                map[map_count].type = e->type; map_count++;
            }
            if (e->type == 1 && e->addr < 0x100000000ULL) {
                uint64_t end64 = e->addr + e->len;
                uint32_t end   = end64 > 0xFFFFF000ULL ? 0xFFFFF000u : (uint32_t)end64;
                /* only whole frames inside the region */
                for (uint32_t f = ((uint32_t)e->addr + PAGE_SIZE - 1) / PAGE_SIZE; f < end / PAGE_SIZE; f++) {
                    if (test(f)) { clear(f); total_frames++; }
                }
                if (end > highest) highest = end;
            }
            p += e->size + sizeof(e->size);  /* `size` does not count itself */
        }
    } else {                                 /* no map: trust mem_upper (RAM from 1 MB up) */
        highest = 0x100000 + mbi->mem_upper * 1024;
        for (uint32_t f = 0x100000 / PAGE_SIZE; f < highest / PAGE_SIZE; f++) { clear(f); total_frames++; }
    }

    pmm_reserve(0, 0x100000);                                        /* first 1 MB  */
    pmm_reserve(V2P(kernel_start), V2P(kernel_end));                /* the kernel  */
    next_hint = 0x100000 / PAGE_SIZE;
}

static uint32_t alloc_unlocked(uint32_t count) {
    uint32_t limit = highest / PAGE_SIZE;
    /* two passes: from the hint to the end, then from the start */
    for (int pass = 0; pass < 2; pass++) {
        uint32_t f = pass ? 0 : next_hint, run = 0;
        for (; f < limit; f++) {
            run = test(f) ? 0 : run + 1;
            if (run == count) {
                uint32_t first = f - count + 1;
                for (uint32_t i = first; i <= f; i++) set(i);
                used_frames += count;
                next_hint = f + 1;
                return first * PAGE_SIZE;
            }
        }
    }
    return 0;                                /* out of memory */
}

/* Interrupts off while we search and mark: no task switch in the middle */
uint32_t pmm_alloc_frames(uint32_t count) {
    if (count == 0) return 0;
    uint32_t flags = irq_save();
    uint32_t addr = alloc_unlocked(count);
    irq_restore(flags);
    return addr;
}

uint32_t pmm_alloc_frame(void) { return pmm_alloc_frames(1); }

void pmm_free_frames(uint32_t addr, uint32_t count) {
    uint32_t flags = irq_save();
    for (uint32_t f = addr / PAGE_SIZE; count--; f++) {
        if (f >= MAX_FRAMES || !test(f)) continue;   /* ignore double frees */
        clear(f);
        used_frames--;
        if (f < next_hint) next_hint = f;
    }
    irq_restore(flags);
}

void pmm_free_frame(uint32_t addr) { pmm_free_frames(addr, 1); }

uint32_t pmm_total_frames(void)    { return total_frames; }
uint32_t pmm_used_frames(void)     { return used_frames; }
uint32_t pmm_highest_address(void) { return highest; }

/* The kernel maps only the first 768 MB of RAM (at KERNEL_BASE), so frames
 * above that are unreachable for it: take them out of the pool. */
void pmm_limit(uint32_t max_addr) {
    if (highest <= max_addr) return;
    for (uint32_t f = max_addr / PAGE_SIZE; f < highest / PAGE_SIZE; f++)
        if (!test(f)) { set(f); total_frames--; }
    highest = max_addr;
}

void pmm_print_map(void) {
    kprintf("BIOS memory map (from GRUB):\n");
    for (int i = 0; i < map_count; i++) {
        uint32_t start = (uint32_t)map[i].addr;
        uint32_t last  = (uint32_t)(map[i].addr + map[i].len - 1);
        uint32_t kb    = (uint32_t)(map[i].len / 1024);
        kprintf("  0x%08X - 0x%08X  %8u KB  %s\n", start, last, kb,
                map[i].type == 1 ? "usable" : "reserved");
    }
}
