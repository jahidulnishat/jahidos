; boot.asm - Multiboot header + entry point. GRUB loads us here in 32-bit protected mode.
MBALIGN  equ 1 << 0
MEMINFO  equ 1 << 1
FLAGS    equ MBALIGN | MEMINFO
MAGIC    equ 0x1BADB002
CHECKSUM equ -(MAGIC + FLAGS)

section .multiboot
align 4
    dd MAGIC
    dd FLAGS
    dd CHECKSUM

section .bss
align 16
stack_bottom:
    resb 16384              ; 16 KiB kernel stack
stack_top:

section .text
global _start
extern kernel_main
_start:
    mov esp, stack_top      ; set up stack (C needs one)
    push ebx                ; arg 2: multiboot info pointer
    push eax                ; arg 1: multiboot magic
    call kernel_main
    cli
.hang:
    hlt
    jmp .hang

section .note.GNU-stack noalloc noexec nowrite progbits
