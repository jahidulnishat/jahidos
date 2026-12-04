/* heap.c - a simple kmalloc / kfree.
 *
 * The heap is a list of blocks. Each block starts with a header
 * (size, free or used, next block). kmalloc walks the list and takes the
 * first free block that is big enough ("first fit"), splitting off the
 * rest. kfree marks the block free and merges it with free neighbours
 * so memory does not get chopped into tiny useless pieces.
 * When nothing fits, the heap grabs more 4 KB frames from the PMM.
 *
 * Several tasks may call kmalloc, so every function runs with interrupts
 * off: no task switch can happen halfway through changing the list.
 */
#include "mm/heap.h"
#include "mm/pmm.h"
#include "arch/memlayout.h"
#include "kernel/panic.h"
#include "arch/irq.h"

#define ALIGN        16
#define MAGIC_USED   0xA110CA7Eu             /* "allocate" */
#define MAGIC_FREE   0xF4EEB10Cu             /* "free block" */
#define GROW_FRAMES  64                      /* grow by at least 256 KB */

struct block {
    uint32_t size;                           /* payload bytes (after the header) */
    uint32_t magic;                          /* MAGIC_USED or MAGIC_FREE         */
    struct block *next;                      /* next block, in address order     */
    uint32_t pad;                            /* keep the header 16 bytes         */
};

static struct block *head;
static uint32_t heap_size;

static void *payload(struct block *b) { return (char *)b + sizeof(struct block); }
static int   adjacent(struct block *a, struct block *b) {
    return (char *)payload(a) + a->size == (char *)b;
}

/* Get more memory from the frame allocator and add it as one free block */
static int grow(size_t need) {
    uint32_t frames = (need + sizeof(struct block) + PAGE_SIZE - 1) / PAGE_SIZE;
    if (frames < GROW_FRAMES) frames = GROW_FRAMES;
    uint32_t addr = pmm_alloc_frames(frames);
    if (!addr) return 0;

    struct block *b = P2V(addr);              /* frames are physical: use the kernel's view */
    b->size  = frames * PAGE_SIZE - sizeof(struct block);
    b->magic = MAGIC_FREE;
    b->next  = 0;
    heap_size += frames * PAGE_SIZE;

    /* insert in address order, so neighbours can be merged */
    if (!head || b < head) { b->next = head; head = b; }
    else {
        struct block *p = head;
        while (p->next && p->next < b) p = p->next;
        b->next = p->next; p->next = b;
    }
    return 1;
}

void heap_init(void) {
    if (!grow(0)) panic("heap_init: no memory for the kernel heap");
}

static void *kmalloc_unlocked(size_t size) {
    size = (size + ALIGN - 1) & ~(size_t)(ALIGN - 1);

    for (int tries = 0; tries < 2; tries++) {
        for (struct block *b = head; b; b = b->next) {
            if (b->magic != MAGIC_FREE || b->size < size) continue;
            /* split if what is left can hold a header + 16 bytes */
            if (b->size >= size + sizeof(struct block) + ALIGN) {
                struct block *rest = (struct block *)((char *)payload(b) + size);
                rest->size  = b->size - size - sizeof(struct block);
                rest->magic = MAGIC_FREE;
                rest->next  = b->next;
                b->size = size;
                b->next = rest;
            }
            b->magic = MAGIC_USED;
            return payload(b);
        }
        if (!grow(size)) return 0;           /* nothing fit: get more frames, try again */
    }
    return 0;
}

void *kmalloc(size_t size) {
    if (size == 0) return 0;
    uint32_t flags = irq_save();
    void *p = kmalloc_unlocked(size);
    irq_restore(flags);
    return p;
}

void kfree(void *ptr) {
    if (!ptr) return;
    struct block *b = (struct block *)((char *)ptr - sizeof(struct block));
    if (b->magic != MAGIC_USED) panic("kfree: bad pointer or double free");
    uint32_t flags = irq_save();
    b->magic = MAGIC_FREE;

    /* merge every run of free neighbours that touch each other */
    for (struct block *p = head; p && p->next; ) {
        if (p->magic == MAGIC_FREE && p->next->magic == MAGIC_FREE && adjacent(p, p->next)) {
            p->size += sizeof(struct block) + p->next->size;
            p->next  = p->next->next;
        } else {
            p = p->next;
        }
    }
    irq_restore(flags);
}

void heap_get_stats(struct heap_stats *s) {
    uint32_t flags = irq_save();
    s->size = heap_size;
    s->used = s->blocks_used = s->blocks_free = 0;
    for (struct block *b = head; b; b = b->next) {
        if (b->magic == MAGIC_USED) { s->used += b->size; s->blocks_used++; }
        else                          s->blocks_free++;
    }
    irq_restore(flags);
}
