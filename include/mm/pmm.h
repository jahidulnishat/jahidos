/* pmm.h - physical memory manager: hands out 4 KB page frames */
#ifndef MM_PMM_H
#define MM_PMM_H
#include <stdint.h>
#include "kernel/multiboot.h"

#define PAGE_SIZE 4096

void     pmm_init(struct multiboot_info *mbi);
uint32_t pmm_alloc_frame(void);              /* physical address, or 0 if none left */
uint32_t pmm_alloc_frames(uint32_t count);   /* `count` frames in a row, or 0       */
void     pmm_free_frame(uint32_t addr);
void     pmm_free_frames(uint32_t addr, uint32_t count);

uint32_t pmm_total_frames(void);             /* usable RAM, in frames       */
uint32_t pmm_used_frames(void);              /* usable frames in use now    */
uint32_t pmm_highest_address(void);          /* end of the highest usable RAM */
void     pmm_limit(uint32_t max_addr);       /* never hand out frames at or above this */
void     pmm_reserve(uint32_t start, uint32_t end);   /* mark [start, end) as used */
void     pmm_print_map(void);                /* print the BIOS memory map   */

#endif
