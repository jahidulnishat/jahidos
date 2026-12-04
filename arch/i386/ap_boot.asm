; ap_boot.asm - how the other CPUs ("application processors", APs) start.
;
; A STARTUP IPI starts a CPU in 16-bit real mode at a page below 1 MB.
; smp.c copies the trampoline below to physical AP_START (0x8000) and
; fills in its three data words, then sends the IPI. The trampoline:
;   1. loads a tiny GDT and switches to 32-bit protected mode
;   2. turns paging on with boot.asm's boot directory (it maps the low
;      64 MB both at 0 and at 0xC0000000, so this page AND the kernel work)
;   3. jumps to ap_entry in the kernel (a high address)
; ap_entry then switches to the real kernel page directory and stack and
; calls ap_main() in smp.c.
;
; The trampoline runs at 0x8000, not where it is linked, so every address
; inside it is computed with T(): its offset in the blob + 0x8000.

AP_START equ 0x8000
%define T(x) ((x) - ap_trampoline + AP_START)

section .rodata
bits 16
global ap_trampoline, ap_trampoline_end, ap_tramp_cr3, ap_tramp_entry
ap_trampoline:
    cli
    cld
    xor ax, ax
    mov ds, ax
    lgdt [T(tramp_gdt_ptr)]
    mov eax, cr0
    or  eax, 1                          ; protected mode on
    mov cr0, eax
    jmp dword 0x08:T(tramp_32)          ; far jump: load the 32-bit code segment

bits 32
tramp_32:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov eax, [T(ap_tramp_cr3)]          ; boot page directory (physical)
    mov cr3, eax
    mov eax, cr4
    or  eax, 0x10                       ; 4 MB pages (the boot directory uses them)
    mov cr4, eax
    mov eax, cr0
    or  eax, 0x80000000                 ; paging on
    mov cr0, eax
    mov eax, [T(ap_tramp_entry)]        ; ap_entry, a high address
    jmp eax

align 8
tramp_gdt:
    dq 0
    dq 0x00CF9A000000FFFF               ; 0x08: code, 0-4 GB
    dq 0x00CF92000000FFFF               ; 0x10: data, 0-4 GB
tramp_gdt_ptr:
    dw 3 * 8 - 1
    dd T(tramp_gdt)
ap_tramp_cr3:   dd 0
ap_tramp_entry: dd 0
ap_trampoline_end:

; ---- in the kernel image: high addresses, paging already on ----
section .text
bits 32
global ap_entry, ipi_wake_stub, spurious_stub
extern ap_kernel_cr3, ap_stack_top, ap_main, lapic_eoi_register

ap_entry:
    mov eax, [ap_kernel_cr3]            ; the real kernel directory (no low mapping)
    mov cr3, eax
    mov esp, [ap_stack_top]             ; this CPU's own stack
    xor ebp, ebp
    call ap_main                        ; never returns
.hang:
    cli
    hlt
    jmp .hang

; IPI_WAKE_VECTOR: only wakes the CPU from hlt. Acknowledge it to the local APIC.
ipi_wake_stub:
    push eax
    mov eax, [lapic_eoi_register]
    mov dword [eax], 0
    pop eax
    iret

; A spurious interrupt from the local APIC: no EOI wanted
spurious_stub:
    iret

section .note.GNU-stack noalloc noexec nowrite progbits
