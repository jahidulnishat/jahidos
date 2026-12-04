/* elf.h - load ELF executables into a process's address space */
#ifndef KERNEL_ELF_H
#define KERNEL_ELF_H
#include <stdint.h>

#define ELF_OK         0
#define ELF_BAD_FILE  -1          /* not an ELF / truncated */
#define ELF_WRONG_ARCH -2         /* not a 32-bit x86 executable */
#define ELF_BAD_ADDR  -3          /* wants memory outside user space */
#define ELF_NO_MEMORY -4

/* Load `data` (size bytes) into address space `dir`. On success stores
 * the entry point in *entry and returns ELF_OK. */
/* Map and fill the program's segments in `dir`. *end = first byte after them. */
int elf_load(uint32_t *dir, const uint8_t *data, uint32_t size, uint32_t *entry, uint32_t *end);
const char *elf_strerror(int err);

#endif
