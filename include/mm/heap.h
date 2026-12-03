/* heap.h - kmalloc / kfree: small memory blocks for the kernel */
#ifndef MM_HEAP_H
#define MM_HEAP_H
#include <stddef.h>
#include <stdint.h>

void  heap_init(void);
void *kmalloc(size_t size);          /* NULL if out of memory; 16-byte aligned */
void  kfree(void *ptr);              /* kfree(NULL) does nothing */

struct heap_stats {
    uint32_t size;                   /* bytes the heap got from the frame allocator */
    uint32_t used;                   /* bytes handed out (without headers)          */
    uint32_t blocks_used, blocks_free;
};
void heap_get_stats(struct heap_stats *s);

#endif
