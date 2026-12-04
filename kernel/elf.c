/* elf.c - an ELF loader for 32-bit x86 executables.
 *
 * An ELF file starts with a header (magic "\x7FELF", CPU type, entry
 * point) and a table of "program headers". Each PT_LOAD header says:
 * copy `filesz` bytes from file offset `offset` to virtual address
 * `vaddr`, and make the region `memsz` bytes long (the rest is zero,
 * that is the .bss). That is all a loader has to do.
 *
 * The file comes from an untrusted source, so every number is checked
 * before we use it: offsets inside the file, addresses inside user space.
 */
#include "kernel/elf.h"
#include "arch/paging.h"
#include "mm/pmm.h"
#include "lib/string.h"

#define USER_STACK_RESERVE (USER_STACK_MAX + 1024 * 1024)   /* the stack area + a gap */

struct elf_header {
    uint8_t  ident[16];                    /* 7F 'E' 'L' 'F', class, endianness, ... */
    uint16_t type, machine;
    uint32_t version, entry, phoff, shoff, flags;
    uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
} __attribute__((packed));

struct elf_phdr {
    uint32_t type, offset, vaddr, paddr, filesz, memsz, flags, align;
} __attribute__((packed));

#define ET_EXEC   2
#define EM_386    3
#define PT_LOAD   1
#define PF_X      1
#define PF_W      2

/* Copy bytes into another address space: find each page's physical frame
 * and write it through the kernel's map of all RAM (P2V). */
static void copy_to_space(uint32_t *dir, uint32_t vaddr, const uint8_t *src, uint32_t n) {
    while (n) {
        uint32_t chunk = PAGE_SIZE - (vaddr & (PAGE_SIZE - 1));
        if (chunk > n) chunk = n;
        memcpy(P2V(paging_virt_to_phys(dir, vaddr)), src, chunk);
        vaddr += chunk; src += chunk; n -= chunk;
    }
}

int elf_load(uint32_t *dir, const uint8_t *data, uint32_t size, uint32_t *entry, uint32_t *end) {
    *end = 0;
    const struct elf_header *h = (const struct elf_header *)data;
    if (size < sizeof *h || h->ident[0] != 0x7F || h->ident[1] != 'E' ||
        h->ident[2] != 'L' || h->ident[3] != 'F')
        return ELF_BAD_FILE;
    if (h->ident[4] != 1 || h->ident[5] != 1 || h->type != ET_EXEC || h->machine != EM_386)
        return ELF_WRONG_ARCH;                         /* 32-bit, little endian, x86 executable */
    if (h->phentsize != sizeof(struct elf_phdr) || h->phoff > size ||
        h->phnum > (size - h->phoff) / sizeof(struct elf_phdr))
        return ELF_BAD_FILE;

    const uint32_t lowest = USER_SPACE_START, highest = USER_STACK_TOP - USER_STACK_RESERVE;
    const struct elf_phdr *ph = (const struct elf_phdr *)(data + h->phoff);
    int entry_ok = 0;

    for (int i = 0; i < h->phnum; i++) {
        const struct elf_phdr *p = &ph[i];
        if (p->type != PT_LOAD || p->memsz == 0) continue;
        if (p->filesz > p->memsz || p->offset > size || p->filesz > size - p->offset)
            return ELF_BAD_FILE;
        if (p->vaddr < lowest || p->memsz > highest - p->vaddr)
            return ELF_BAD_ADDR;

        /* code pages read-only for the program, data pages writable */
        uint32_t flags = PAGE_USER | ((p->flags & PF_W) ? PAGE_WRITE : 0);
        if (!paging_alloc_user(dir, p->vaddr, p->memsz, flags)) return ELF_NO_MEMORY;
        copy_to_space(dir, p->vaddr, data + p->offset, p->filesz);   /* .bss: already zero */

        if (p->vaddr + p->memsz > *end) *end = p->vaddr + p->memsz;   /* the heap starts after it */
        if ((p->flags & PF_X) && h->entry >= p->vaddr && h->entry < p->vaddr + p->memsz)
            entry_ok = 1;
    }
    if (!entry_ok) return ELF_BAD_ADDR;                 /* entry point not in loaded code */
    *entry = h->entry;
    return ELF_OK;
}

const char *elf_strerror(int err) {
    switch (err) {
    case ELF_OK:         return "ok";
    case ELF_BAD_FILE:   return "not a valid ELF file";
    case ELF_WRONG_ARCH: return "not a 32-bit x86 executable";
    case ELF_BAD_ADDR:   return "addresses outside user space";
    case ELF_NO_MEMORY:  return "out of memory";
    }
    return "unknown error";
}
