; gdt_flush.asm - load the new GDT and reload every segment register.
; Must be assembly: C cannot change CS directly.
global gdt_flush
section .text
gdt_flush:
    mov eax, [esp + 4]      ; argument: address of gdt_ptr
    lgdt [eax]              ; tell the CPU where the table is

    mov ax, 0x10            ; 0x10 = kernel data segment
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    jmp 0x08:.reload_cs     ; far jump reloads CS with 0x08 (kernel code)
.reload_cs:
    ret

section .note.GNU-stack noalloc noexec nowrite progbits
