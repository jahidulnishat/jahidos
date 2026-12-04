/* user.ld - linker script for user programs (separate ELF executables).
 * Every program is loaded at 0x40000000, inside the private user space
 * (4 MB - 3 GB) of its own process. Code and data go on separate pages, so the
 * loader can make code read-only. */
ENTRY(_start)

SECTIONS
{
    . = 0x40000000;
    .text   : { *(.text.start) *(.text .text.*) }
    .rodata : { *(.rodata .rodata.*) }

    . = ALIGN(4096);
    .data   : { *(.data .data.*) }
    .bss    : { *(.bss .bss.*) *(COMMON) }

    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
