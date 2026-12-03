/* paging.h - turn on x86 paging with an identity map (virtual == physical) */
#ifndef ARCH_PAGING_H
#define ARCH_PAGING_H
#include <stdint.h>

void     paging_init(void);              /* call after pmm_init */
int      paging_enabled(void);
uint32_t paging_mapped_bytes(void);      /* how much memory is identity-mapped */
uint32_t paging_directory(void);         /* physical address of the page directory */
uint32_t paging_tables(void);            /* number of page tables in use */

#endif
