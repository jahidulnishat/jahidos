; usermode.asm - jump from the kernel (ring 0) into user code (ring 3).
; void enter_user_mode(uint32_t eip, uint32_t user_esp);
;
; There is no "jump to ring 3" instruction. Instead we build the stack
; frame that `iret` expects after an interrupt from user mode:
;     [eip] [cs] [eflags] [esp] [ss]
; and execute iret. The CPU "returns" into ring 3 at eip, using the
; user stack. Must be assembly: C cannot load segment registers or iret.

global enter_user_mode
section .text
enter_user_mode:
    mov ecx, [esp + 4]      ; eip: where the user program starts
    mov edx, [esp + 8]      ; esp: top of the user stack

    mov ax, 0x23            ; user data selector (GDT entry 4, RPL 3)
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

    push dword 0x23         ; ss  (user data)
    push edx                ; esp (user stack)
    pushf
    pop eax
    or eax, 0x200           ; IF=1: interrupts stay on in user mode
    push eax                ; eflags
    push dword 0x1B         ; cs  (user code: GDT entry 3, RPL 3)
    push ecx                ; eip
    iret                    ; -> ring 3

section .note.GNU-stack noalloc noexec nowrite progbits
