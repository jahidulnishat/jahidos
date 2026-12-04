; isr.asm - entry points for CPU exceptions 0-31.
; Each stub pushes the same layout onto the stack, then jumps to
; isr_common, which saves all registers and calls isr_handler() in C.

extern isr_handler

; Some exceptions push an error code, some don't.
; For the ones that don't, push a dummy 0 so the stack always looks the same.
%macro ISR_NOERR 1
isr%1:
    push dword 0            ; dummy error code
    push dword %1           ; interrupt number
    jmp isr_common
%endmacro

%macro ISR_ERR 1
isr%1:
    ; CPU already pushed the error code
    push dword %1           ; interrupt number
    jmp isr_common
%endmacro

section .text
ISR_NOERR 0     ; divide by zero
ISR_NOERR 1     ; debug
ISR_NOERR 2     ; non-maskable interrupt
ISR_NOERR 3     ; breakpoint
ISR_NOERR 4     ; overflow
ISR_NOERR 5     ; bound range exceeded
ISR_NOERR 6     ; invalid opcode
ISR_NOERR 7     ; device not available
ISR_ERR   8     ; double fault
ISR_NOERR 9     ; coprocessor segment overrun
ISR_ERR   10    ; invalid TSS
ISR_ERR   11    ; segment not present
ISR_ERR   12    ; stack-segment fault
ISR_ERR   13    ; general protection fault
ISR_ERR   14    ; page fault
ISR_NOERR 15    ; reserved
ISR_NOERR 16    ; x87 floating point
ISR_ERR   17    ; alignment check
ISR_NOERR 18    ; machine check
ISR_NOERR 19    ; SIMD floating point
ISR_NOERR 20    ; virtualization
ISR_ERR   21    ; control protection
ISR_NOERR 22
ISR_NOERR 23
ISR_NOERR 24
ISR_NOERR 25
ISR_NOERR 26
ISR_NOERR 27
ISR_NOERR 28
ISR_ERR   29    ; VMM communication
ISR_ERR   30    ; security exception
ISR_NOERR 31

; int 0x80: system calls from user programs (ring 3)
global isr128
ISR_NOERR 128

isr_common:
    pusha                   ; save eax, ecx, edx, ebx, esp, ebp, esi, edi
    mov ax, ds
    push eax                ; save data segment

    mov ax, 0x10            ; switch to kernel data segment
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

    push esp                ; arg: pointer to struct registers
    call isr_handler
    add esp, 4

    pop eax                 ; restore data segment
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    popa
    add esp, 8              ; drop int_no and err_code
    iret                    ; return to where the exception happened

; Table of stub addresses so idt.c can loop over them
section .data
global isr_stub_table
isr_stub_table:
%assign i 0
%rep 32
    dd isr%+i
%assign i i+1
%endrep

section .note.GNU-stack noalloc noexec nowrite progbits
