/* linker.ld - place the kernel at 1 MiB, Multiboot header first */
ENTRY(_start)

SECTIONS
{
    . = 1M;
    kernel_start = .;          /* first byte of the kernel image */

    .text BLOCK(4K) : ALIGN(4K)
    {
        *(.multiboot)
        *(.text .text.*)
    }
    .rodata BLOCK(4K) : ALIGN(4K) { *(.rodata .rodata.*) }
    .data   BLOCK(4K) : ALIGN(4K) { *(.data .data.*) }

    .bss    BLOCK(4K) : ALIGN(4K)
    {
        *(COMMON)
        *(.bss .bss.*)
    }

    kernel_end = .;            /* first free byte after the kernel */
}
