/* paging.h - virtual memory: the shared kernel map and per-process address spaces */
#ifndef ARCH_PAGING_H
#define ARCH_PAGING_H
#include <stdint.h>
#include "arch/memlayout.h"

#define PAGE_PRESENT 0x1
#define PAGE_WRITE   0x2
#define PAGE_USER    0x4
#define PAGE_NOCACHE 0x10                   /* device memory: no caching */
#define PAGE_DEVICE  0x200                  /* (a bit free for the OS) not RAM: never pmm_free it */

void      paging_init(void);                /* call after pmm_init */
int       paging_enabled(void);
uint32_t  paging_mapped_bytes(void);        /* how much RAM the kernel maps at KERNEL_BASE */
void     *paging_map_mmio(uint32_t phys, uint32_t size);   /* device memory -> kernel pointer, 0 = full */
uint32_t *paging_kernel_directory(void);
uint32_t  paging_tables(void);              /* kernel page tables */

/* Address spaces */
uint32_t *paging_new_directory(void);       /* kernel part shared, user part empty; NULL = no memory */
void      paging_destroy_directory(uint32_t *dir);   /* frees all user pages; must not be active */
uint32_t *paging_current_directory(void);
void      paging_switch(uint32_t *dir);     /* load CR3 */
int       paging_map(uint32_t *dir, uint32_t virt, uint32_t phys, uint32_t flags);   /* 0 / -1 */
/* map fresh zeroed frames over [virt, virt+size); returns virt, or 0 if out of memory */
uint32_t  paging_alloc_user(uint32_t *dir, uint32_t virt, uint32_t size, uint32_t flags);
uint32_t  paging_virt_to_phys(uint32_t *dir, uint32_t virt);   /* 0 if not mapped */
void      paging_unmap_user(uint32_t *dir, uint32_t virt);   /* free one user page */
uint32_t  paging_user_pages(uint32_t *dir);  /* mapped user pages (for ps) */
/* Demand paging: called for a user page that is not mapped; returns 1 if it
 * mapped it (the address was a valid heap/stack page). Used by the checks below. */
void      paging_set_lazy_handler(int (*handler)(uint32_t addr));

/* 1 if ring 3 (in the CURRENT address space) may access [addr, addr+size) */
int       paging_user_can_access(uint32_t addr, uint32_t size);
int       paging_user_can_write(uint32_t addr, uint32_t size);    /* ... and the program may write it */

#endif
