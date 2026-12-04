; boot.asm - Multiboot header + entry point. GRUB loads us here in 32-bit protected mode.
;
; The kernel is linked at 0xC0100000 (the "higher half") but GRUB puts it at
; physical 1 MB and jumps in with paging OFF. So the first instructions
; may only use physical addresses: they switch paging on with a tiny boot
; page directory that maps the first 64 MB twice, with 4 MB pages (PSE):
;   virtual 0x00000000.. -> physical 0..   (so the next instruction still works)
;   virtual 0xC0000000.. -> physical 0..   (where the kernel is linked)
; then jump up to the high addresses. paging_init() later replaces this
; directory with the real one, which has no low mapping at all.

MBALIGN  equ 1 << 0
MEMINFO  equ 1 << 1
FLAGS    equ MBALIGN | MEMINFO
MAGIC    equ 0x1BADB002
CHECKSUM equ -(MAGIC + FLAGS)

KERNEL_BASE equ 0xC0000000
KERNEL_PDE  equ 768               ; KERNEL_BASE / 4 MB
BOOT_MAPPED equ 16                ; 16 x 4 MB = the first 64 MB
PDE_4MB     equ 0x83              ; present + writable + 4 MB page

section .multiboot
align 4
    dd MAGIC
    dd FLAGS
    dd CHECKSUM

section .data
align 4096
global boot_page_directory         ; the other CPUs start with it too (smp.c)
boot_page_directory:
%assign i 0
%rep BOOT_MAPPED
    dd (i << 22) | PDE_4MB        ; low identity mapping, only for the jump
%assign i i + 1
%endrep
    times KERNEL_PDE - BOOT_MAPPED dd 0
%assign i 0
%rep BOOT_MAPPED
    dd (i << 22) | PDE_4MB        ; 0xC0000000 + x -> physical x
%assign i i + 1
%endrep
    times 1024 - KERNEL_PDE - BOOT_MAPPED dd 0

section .bss
align 16
stack_bottom:
    resb 16384              ; 16 KiB kernel stack
stack_top:

section .text
global _start
extern kernel_main
_start:                     ; running at a PHYSICAL address, paging off
    mov ecx, boot_page_directory - KERNEL_BASE
    mov cr3, ecx
    mov ecx, cr4
    or  ecx, 0x10           ; CR4.PSE: allow 4 MB pages
    mov cr4, ecx
    mov ecx, cr0
    or  ecx, 0x80000000     ; CR0.PG: paging on
    mov cr0, ecx
    lea ecx, [higher_half]  ; an absolute (high) address
    jmp ecx

higher_half:                ; from here on we run at 0xC01xxxxx
    mov esp, stack_top      ; set up stack (C needs one)
    push ebx                ; arg 2: multiboot info pointer (PHYSICAL)
    push eax                ; arg 1: multiboot magic
    call kernel_main
    cli
.hang:
    hlt
    jmp .hang

section .note.GNU-stack noalloc noexec nowrite progbits
