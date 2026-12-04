/* modules.h - files GRUB loaded into memory at boot (Multiboot modules) */
#ifndef KERNEL_MODULES_H
#define KERNEL_MODULES_H
#include <stdint.h>
#include "kernel/multiboot.h"

#define MODULE_NAME_LEN 16

struct module {
    char     name[MODULE_NAME_LEN];
    uint32_t start;                      /* kernel (virtual) address of the file */
    uint32_t size;
};

void modules_init(struct multiboot_info *mbi);   /* call right after pmm_init */
int  modules_count(void);
const struct module *modules_get(int i);
const struct module *modules_find(const char *name);   /* NULL if not loaded */

#endif
