; switch.asm - switch from one task to another.
; void switch_context(uint32_t *old_esp, uint32_t new_esp);
;
; Saves the registers C expects to survive a call (ebp, ebx, esi, edi)
; on the OLD task's stack, stores its stack pointer, loads the NEW
; task's stack pointer and pops the same registers back. The final `ret`
; then returns into wherever the new task was when it was switched out.
; Must be assembly: C cannot change the stack pointer.

global switch_context
section .text
switch_context:
    mov eax, [esp + 4]      ; eax = &old->esp
    mov edx, [esp + 8]      ; edx = new->esp

    push ebp                ; save old task's callee-saved registers
    push ebx
    push esi
    push edi
    mov [eax], esp          ; old->esp = current stack pointer

    mov esp, edx            ; --- now on the new task's stack ---
    pop edi
    pop esi
    pop ebx
    pop ebp
    ret                     ; continue the new task

section .note.GNU-stack noalloc noexec nowrite progbits
