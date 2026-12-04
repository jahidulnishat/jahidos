/* ulib.c - start-up code, system call wrappers and print helpers.
 * Linked into EVERY user program (see user/user.ld and the Makefile). */
#include "user/ulib.h"

/* Every system call: number in EAX, arguments in EBX/ECX/EDX, result in EAX */
static int32_t syscall(uint32_t num, uint32_t a, uint32_t b, uint32_t c) {
    int32_t ret;
    __asm__ volatile ("int $0x80" : "=a"(ret) : "a"(num), "b"(a), "c"(b), "d"(c) : "memory");
    return ret;
}

int32_t  sys_write(int fd, const void *buf, uint32_t len) { return syscall(SYS_WRITE, (uint32_t)fd, (uint32_t)buf, len); }
int32_t  sys_read(int fd, void *buf, uint32_t len)        { return syscall(SYS_READ, (uint32_t)fd, (uint32_t)buf, len); }
void     sys_sleep(uint32_t ms)                 { syscall(SYS_SLEEP, ms, 0, 0); }
int32_t  sys_getpid(void)                       { return syscall(SYS_GETPID, 0, 0, 0); }
uint32_t sys_uptime(void)                       { return (uint32_t)syscall(SYS_UPTIME, 0, 0, 0); }
int32_t  sys_open(const char *path, int flags)  { return syscall(SYS_OPEN, (uint32_t)path, (uint32_t)flags, 0); }
int32_t  sys_close(int fd)                      { return syscall(SYS_CLOSE, (uint32_t)fd, 0, 0); }
int32_t  sys_seek(int fd, uint32_t pos)         { return syscall(SYS_SEEK, (uint32_t)fd, pos, 0); }
int32_t  sys_readdir(const char *dir, uint32_t i, struct dirinfo *out) {
    return syscall(SYS_READDIR, (uint32_t)dir, i, (uint32_t)out);
}
int32_t  sys_stat(const char *path, struct dirinfo *out) { return syscall(SYS_STAT, (uint32_t)path, (uint32_t)out, 0); }
int32_t  sys_mkdir(const char *path)            { return syscall(SYS_MKDIR, (uint32_t)path, 0, 0); }
int32_t  sys_unlink(const char *path)           { return syscall(SYS_UNLINK, (uint32_t)path, 0, 0); }
int32_t  sys_chdir(const char *path)            { return syscall(SYS_CHDIR, (uint32_t)path, 0, 0); }
int32_t  sys_getcwd(char *buf, uint32_t size)   { return syscall(SYS_GETCWD, (uint32_t)buf, size, 0); }

void sys_exit(int code) {
    syscall(SYS_EXIT, (uint32_t)code, 0, 0);
    for (;;) { }                    /* never reached */
}

/* The ELF entry point: the kernel jumps here in ring 3.
 * Runs main() and passes its return value to exit(). */
__attribute__((section(".text.start"))) void _start(void) {
    sys_exit(main());
}

/* ---- strings (the compiler may call memcpy/memset for us too) ---- */

size_t strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }

int strcmp(const char *a, const char *b) {
    while (*a && *a == *b) { a++; b++; }
    return (unsigned char)*a - (unsigned char)*b;
}

void *memcpy(void *dst, const void *src, size_t n) {
    uint8_t *d = dst; const uint8_t *s = src;
    while (n--) *d++ = *s++;
    return dst;
}

void *memset(void *dst, int c, size_t n) {
    uint8_t *d = dst;
    while (n--) *d++ = (uint8_t)c;
    return dst;
}

/* ---- printing ---- */

void print(const char *s) { sys_write(STDOUT, s, strlen(s)); }

void print_num(int32_t v) {
    char buf[12];
    int i = 11;
    uint32_t u = v < 0 ? -(uint32_t)v : (uint32_t)v;
    buf[i] = '\0';
    do { buf[--i] = '0' + u % 10; u /= 10; } while (u);
    if (v < 0) buf[--i] = '-';
    print(buf + i);
}

void print_hex(uint32_t v) {
    char buf[11] = "0x";
    for (int i = 0; i < 8; i++) buf[2 + i] = "0123456789ABCDEF"[(v >> (28 - 4 * i)) & 0xF];
    buf[10] = '\0';
    print(buf);
}

const char *strerror(int32_t err) {
    static const char *names[] = {
        "ok", "bad address", "no such system call", "bad file descriptor",
        "too many open files", "invalid argument", "out of memory",
        "no such file or directory", "already exists", "not a directory",
        "is a directory", "directory not empty", "no space left",
        "I/O error", "file too big", "bad name",
    };
    if (err > 0 || -err >= (int32_t)(sizeof names / sizeof names[0])) return "unknown error";
    return names[-err];
}

uint32_t get_cpl(void) {
    uint32_t cs;
    __asm__ volatile ("mov %%cs, %0" : "=r"(cs));
    return cs & 3;                  /* low 2 bits of CS = privilege level */
}
