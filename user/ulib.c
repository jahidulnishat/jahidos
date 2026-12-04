/* ulib.c - system call wrappers and print helpers for user programs.
 * Compiled into the .user section (see boot/linker.ld). */
#define USER_CODE
#include "user/ulib.h"
#include "kernel/syscall.h"

/* Every system call: number in EAX, arguments in EBX/ECX/EDX, result in EAX */
static int32_t syscall(uint32_t num, uint32_t a, uint32_t b) {
    int32_t ret;
    __asm__ volatile ("int $0x80" : "=a"(ret) : "a"(num), "b"(a), "c"(b) : "memory");
    return ret;
}

int32_t  sys_write(const char *t, uint32_t len) { return syscall(SYS_WRITE, (uint32_t)t, len); }
void     sys_sleep(uint32_t ms)                 { syscall(SYS_SLEEP, ms, 0); }
int32_t  sys_getpid(void)                       { return syscall(SYS_GETPID, 0, 0); }
uint32_t sys_uptime(void)                       { return (uint32_t)syscall(SYS_UPTIME, 0, 0); }

void sys_exit(int code) {
    syscall(SYS_EXIT, (uint32_t)code, 0);
    for (;;) { }                    /* never reached */
}

/* A program's main() returns here (process.c puts this address on the stack) */
void user_exit_trampoline(void) { sys_exit(0); }

void print(const char *s) {
    uint32_t n = 0;
    while (s[n]) n++;
    sys_write(s, n);
}

void print_num(int32_t v) {
    char buf[12];
    int i = 11;
    uint32_t u = v < 0 ? -(uint32_t)v : (uint32_t)v;
    buf[i] = '\0';
    do { buf[--i] = '0' + u % 10; u /= 10; } while (u);
    if (v < 0) buf[--i] = '-';
    print(buf + i);
}

uint32_t get_cpl(void) {
    uint32_t cs;
    __asm__ volatile ("mov %%cs, %0" : "=r"(cs));
    return cs & 3;                  /* low 2 bits of CS = privilege level */
}
