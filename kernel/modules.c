/* modules.c - remember the files GRUB loaded for us.
 *
 * grub.cfg has lines like  `module /boot/programs/hello.elf hello`.
 * GRUB copies each file into RAM and tells us where (Multiboot info).
 * We save name, address and size, and mark that RAM as used in the frame
 * allocator - otherwise the kernel could hand it out and overwrite it.
 * This must run before anything allocates memory.
 */
#include "kernel/modules.h"
#include "mm/pmm.h"
#include "arch/memlayout.h"
#include "lib/string.h"

#define MAX_MODULES 16

static struct module mods[MAX_MODULES];
static int count;

void modules_init(struct multiboot_info *mbi) {
    if (!(mbi->flags & MB_FLAG_MODS)) return;
    struct multiboot_module *m = P2V(mbi->mods_addr);     /* GRUB gives physical addresses */

    for (uint32_t i = 0; i < mbi->mods_count && count < MAX_MODULES; i++) {
        struct module *dst = &mods[count++];
        const char *name = m[i].cmdline ? P2V(m[i].cmdline) : 0;
        int n = 0;
        while (name && name[n] && name[n] != ' ' && n < MODULE_NAME_LEN - 1) { dst->name[n] = name[n]; n++; }
        dst->name[n] = '\0';
        dst->start = (uint32_t)P2V(m[i].start);
        dst->size  = m[i].end - m[i].start;
        pmm_reserve(m[i].start, m[i].end);
    }
}

int modules_count(void) { return count; }

const struct module *modules_get(int i) { return (i >= 0 && i < count) ? &mods[i] : 0; }

const struct module *modules_find(const char *name) {
    for (int i = 0; i < count; i++) if (strcmp(mods[i].name, name) == 0) return &mods[i];
    return 0;
}
