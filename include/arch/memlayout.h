/* memlayout.h - where things live in the 4 GB virtual address space.
 *
 *   0x00000000 - 0x003FFFFF   never mapped: NULL and small bad pointers fault
 *   0x00400000 - 0xBFFFFFFF   user space, private to each process
 *   0xC0000000 - 0xEFFFFFFF   all physical RAM (up to 768 MB): virt = phys + KERNEL_BASE
 *                             (the kernel itself runs at 0xC0100000 = phys 1 MB)
 *   0xF0000000 - 0xF0FFFFFF   device memory window (the graphics framebuffer)
 *
 * Everything from KERNEL_BASE up is kernel-only and SHARED by every page
 * directory; its page tables are all created at boot.
 */
#ifndef ARCH_MEMLAYOUT_H
#define ARCH_MEMLAYOUT_H
#include <stdint.h>

#define KERNEL_BASE      0xC0000000u
#define KERNEL_PHYS_MAX  0x30000000u        /* RAM above 768 MB is not used */
#define MMIO_BASE        0xF0000000u
#define MMIO_SIZE        0x01000000u        /* 16 MB */

#define USER_SPACE_START 0x00400000u
#define USER_SPACE_END   KERNEL_BASE
#define USER_STACK_TOP   USER_SPACE_END     /* user stacks grow down from here */
#define USER_STACK_MAX   (1024 * 1024)      /* ... on demand, up to 1 MB */
#define USER_FB_BASE     0x30000000u        /* the screen, for a program in graphics mode */

/* physical address <-> kernel pointer */
#define P2V(a) ((void *)((uint32_t)(a) + KERNEL_BASE))
#define V2P(a) ((uint32_t)(a) - KERNEL_BASE)

#endif
