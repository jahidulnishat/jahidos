/* sysinfo.h - facts about the machine that kernel_main collects at boot */
#ifndef KERNEL_SYSINFO_H
#define KERNEL_SYSINFO_H
#include <stdint.h>

struct sysinfo {
    uint32_t mem_lower_kb;     /* from Multiboot: RAM below 1 MB */
    uint32_t mem_upper_kb;     /* from Multiboot: RAM above 1 MB */
};

extern struct sysinfo sysinfo;

#endif
