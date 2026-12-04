/* linker.ld - a "higher half" kernel: linked to run at 0xC0100000
 * (virtual), but loaded by GRUB at 1 MiB (physical). AT(...) gives each
 * section its physical load address; boot.asm turns paging on before
 * any code that uses the high addresses runs. Multiboot header first. */
KERNEL_BASE = 0xC0000000;

SECTIONS
{
    . = KERNEL_BASE + 1M;
    kernel_start = .;          /* first byte of the kernel image (virtual) */
    .text ALIGN(4K) : AT(ADDR(.text) - KERNEL_BASE)
    {
        *(.multiboot)
        *(.text .text.*)
    }
    .rodata ALIGN(4K) : AT(ADDR(.rodata) - KERNEL_BASE) { *(.rodata .rodata.*) }
    .data   ALIGN(4K) : AT(ADDR(.data) - KERNEL_BASE)   { *(.data .data.*) }
    .bss    ALIGN(4K) : AT(ADDR(.bss) - KERNEL_BASE)
    {
        *(COMMON)
        *(.bss .bss.*)
    }
    kernel_end = .;            /* first free byte after the kernel (virtual) */
}

/* The entry point is a virtual address. GRUB finds the segment that holds
 * it and jumps to the matching PHYSICAL address, with paging off. */
ENTRY(_start)
