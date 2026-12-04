/* paging.h - virtual memory: the shared kernel map and per-process address spaces */
#ifndef ARCH_PAGING_H
#define ARCH_PAGING_H
#include <stdint.h>

#define PAGE_PRESENT 0x1
#define PAGE_WRITE   0x2
#define PAGE_USER    0x4

/* Memory layout of every address space */
#define USER_SPACE_START 0x40000000u        /* 0 - 1 GB: kernel (identity), shared  */
#define USER_SPACE_END   0xC0000000u        /* 1 - 3 GB: private to each process    */
#define USER_STACK_TOP   USER_SPACE_END     /* user stacks grow down from here      */

void      paging_init(void);                /* call after pmm_init */
int       paging_enabled(void);
uint32_t  paging_mapped_bytes(void);        /* how much memory is identity-mapped */
uint32_t *paging_kernel_directory(void);
uint32_t  paging_tables(void);              /* kernel page tables */

/* Kernel pages: give (user=1) or take away (user=0) ring-3 access */
void      paging_set_user(uint32_t addr, uint32_t size, int user);

/* Address spaces */
uint32_t *paging_new_directory(void);       /* kernel part shared, user part empty; NULL = no memory */
void      paging_destroy_directory(uint32_t *dir);   /* frees all user pages; must not be active */
uint32_t *paging_current_directory(void);
void      paging_switch(uint32_t *dir);     /* load CR3 */
int       paging_map(uint32_t *dir, uint32_t virt, uint32_t phys, uint32_t flags);   /* 0 / -1 */
/* map fresh zeroed frames over [virt, virt+size); returns virt, or 0 if out of memory */
uint32_t  paging_alloc_user(uint32_t *dir, uint32_t virt, uint32_t size, uint32_t flags);
uint32_t  paging_virt_to_phys(uint32_t *dir, uint32_t virt);   /* 0 if not mapped */

/* 1 if ring 3 (in the CURRENT address space) may access [addr, addr+size) */
int       paging_user_can_access(uint32_t addr, uint32_t size);

#endif
