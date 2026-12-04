/* linker.ld - place the kernel at 1 MiB, Multiboot header first */
ENTRY(_start)

SECTIONS
{
    . = 1M;
    kernel_start = .;          /* first byte of the kernel image */

    .text BLOCK(4K) : ALIGN(4K)
    {
        *(.multiboot)
        EXCLUDE_FILE(build/user/*) *(.text .text.*)
    }
    .rodata BLOCK(4K) : ALIGN(4K) { EXCLUDE_FILE(build/user/*) *(.rodata .rodata.*) }
    .data   BLOCK(4K) : ALIGN(4K) { EXCLUDE_FILE(build/user/*) *(.data .data.*) }

    /* User programs (the user/ folder): code AND data together, on their
     * own pages. Only these pages are reachable from ring 3. */
    .user   BLOCK(4K) : ALIGN(4K)
    {
        user_start = .;
        build/user/*(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.* COMMON)
        . = ALIGN(4K);
        user_end = .;
    }

    .bss    BLOCK(4K) : ALIGN(4K)
    {
        *(COMMON)
        *(.bss .bss.*)
    }

    kernel_end = .;            /* first free byte after the kernel */
}
