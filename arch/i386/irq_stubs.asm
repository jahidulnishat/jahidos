; irq_stubs.asm - entry points for hardware interrupts IRQ 0-15.
; After the PIC remap, IRQ n arrives as interrupt 32+n.
; Each stub pushes a dummy error code and its interrupt number so the
; stack looks exactly like an exception (struct registers in include/arch/idt.h).

extern irq_handler

%macro IRQ 1
irq%1:
    push dword 0            ; no error code for IRQs
    push dword 32 + %1      ; interrupt number
    jmp irq_common
%endmacro

section .text
%assign i 0
%rep 16
IRQ i
%assign i i+1
%endrep

irq_common:
    pusha                   ; save general registers
    mov ax, ds
    push eax                ; save data segment

    mov ax, 0x10            ; kernel data segment
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

    push esp                ; arg: pointer to struct registers
    call irq_handler
    add esp, 4

    pop eax
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    popa
    add esp, 8              ; drop int_no and dummy error code
    iret

; Table of stub addresses so arch/i386/irq.c can loop over them
section .data
global irq_stub_table
irq_stub_table:
%assign i 0
%rep 16
    dd irq%+i
%assign i i+1
%endrep

section .note.GNU-stack noalloc noexec nowrite progbits
