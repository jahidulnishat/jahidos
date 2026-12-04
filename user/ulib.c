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
int32_t  sys_spawn(const char *prog, const char *args, int flags) {
    return syscall(SYS_SPAWN, (uint32_t)prog, (uint32_t)args, (uint32_t)flags);
}
int32_t  sys_wait(int32_t pid)                  { return syscall(SYS_WAIT, (uint32_t)pid, 0, 0); }

void *sys_sbrk(int32_t inc) {
    int32_t r = syscall(SYS_SBRK, (uint32_t)inc, 0, 0);
    return (r < 0 && r > -100) ? (void *)-1 : (void *)r;   /* heap addresses are < 3 GB */
}
int32_t  sys_meminfo(void)                      { return syscall(SYS_MEMINFO, 0, 0, 0); }
int32_t  sys_resolve(const char *name, uint32_t *ip) { return syscall(SYS_RESOLVE, (uint32_t)name, (uint32_t)ip, 0); }
int32_t  sys_connect(uint32_t ip, uint16_t port)  { return syscall(SYS_CONNECT, ip, port, 0); }
int32_t  sys_send(int sd, const void *buf, uint32_t len) { return syscall(SYS_SEND, (uint32_t)sd, (uint32_t)buf, len); }
int32_t  sys_recv(int sd, void *buf, uint32_t len) { return syscall(SYS_RECV, (uint32_t)sd, (uint32_t)buf, len); }
int32_t  sys_sclose(int sd)                     { return syscall(SYS_SCLOSE, (uint32_t)sd, 0, 0); }
int32_t  sys_gfx_open(int w, int h, struct gfxinfo *info) { return syscall(SYS_GFX_OPEN, (uint32_t)w, (uint32_t)h, (uint32_t)info); }
int32_t  sys_gfx_close(void)                    { return syscall(SYS_GFX_CLOSE, 0, 0, 0); }
int32_t  sys_mouse(struct mouseinfo *m)         { return syscall(SYS_MOUSE, (uint32_t)m, 0, 0); }
int32_t  sys_getkey(void)                       { return syscall(SYS_GETKEY, 0, 0, 0); }

void sys_exit(int code) {
    syscall(SYS_EXIT, (uint32_t)code, 0, 0);
    for (;;) { }                    /* never reached */
}

/* The ELF entry point: the kernel jumps here in ring 3 with argc and argv
 * on the stack, laid out like a normal call. Runs main() and passes its
 * return value to exit(). */
__attribute__((section(".text.start"))) void _start(int argc, char **argv) {
    sys_exit(main(argc, argv));
}

/* ---- strings (the compiler may call memcpy/memset for us too) ---- */

size_t strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }

int strcmp(const char *a, const char *b) {
    while (*a && *a == *b) { a++; b++; }
    return (unsigned char)*a - (unsigned char)*b;
}

int strncmp(const char *a, const char *b, size_t n) {
    for (; n && *a && *a == *b; n--) { a++; b++; }
    return n ? (unsigned char)*a - (unsigned char)*b : 0;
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

/* ---- malloc / free ----
 * The heap is one growing region from sbrk. Blocks lie back to back, each
 * with a 16-byte header; free blocks are reused (first fit), split when
 * much too big, and merged with a free neighbour. */
struct mblock {
    uint32_t size;                  /* bytes after the header */
    uint32_t free;
    struct mblock *next;            /* the next block in memory, or 0 */
    uint32_t magic;
};
#define MBLOCK_MAGIC 0x4D454D21     /* "MEM!" */
#define MIN_GROW     (16 * 1024)
static struct mblock *heap_first, *heap_last;

void *malloc(size_t size) {
    if (size == 0 || size > 0x40000000) return 0;
    size = (size + 15) & ~(size_t)15;
    for (struct mblock *b = heap_first; b; b = b->next) {
        if (!b->free || b->size < size) continue;
        if (b->size >= size + sizeof(struct mblock) + 64) {          /* split */
            struct mblock *rest = (struct mblock *)((uint8_t *)(b + 1) + size);
            rest->size = b->size - size - sizeof(struct mblock);
            rest->free = 1; rest->next = b->next; rest->magic = MBLOCK_MAGIC;
            if (heap_last == b) heap_last = rest;
            b->next = rest; b->size = size;
        }
        b->free = 0;
        return b + 1;
    }
    uint32_t grow = size + sizeof(struct mblock);                     /* nothing fits: grow */
    if (grow < MIN_GROW) grow = MIN_GROW;
    struct mblock *b = sys_sbrk((int32_t)grow);
    if (b == (void *)-1) return 0;
    b->size = grow - sizeof(struct mblock);
    b->free = 1; b->next = 0; b->magic = MBLOCK_MAGIC;
    if (heap_last) heap_last->next = b; else heap_first = b;
    heap_last = b;
    if (heap_last != heap_first) {                /* merge with a free block just before it */
        struct mblock *p = heap_first;
        while (p->next != b) p = p->next;
        if (p->free) { p->size += sizeof(struct mblock) + b->size; p->next = 0; heap_last = p; }
    }
    return malloc(size);                          /* now it fits */
}

void free(void *ptr) {
    if (!ptr) return;
    struct mblock *b = (struct mblock *)ptr - 1;
    if (b->magic != MBLOCK_MAGIC || b->free) { print("free(): bad pointer\n"); sys_exit(EXIT_CRASHED); }
    b->free = 1;
    for (struct mblock *p = heap_first; p; p = p->next)      /* merge free neighbours */
        while (p->free && p->next && p->next->free) {
            if (p->next == heap_last) heap_last = p;
            p->size += sizeof(struct mblock) + p->next->size;
            p->next = p->next->next;
        }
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

void print_padded(const char *s, int width) {
    print(s);
    for (int n = (int)strlen(s); n < width; n++) print(" ");
}

void print_num_padded(int32_t v, int width) {
    int digits = v <= 0 ? 1 : 0;
    for (int32_t t = v; t; t /= 10) digits++;
    for (int n = digits; n < width; n++) print(" ");
    print_num(v);
}

int atoi(const char *s) {
    int sign = 1, n = 0;
    if (*s == '-') { sign = -1; s++; }
    while (*s >= '0' && *s <= '9') n = n * 10 + (*s++ - '0');
    return sign * n;
}

/* ---- keyboard ---- */

int getchar(void) {
    unsigned char c;
    return sys_read(STDIN, &c, 1) == 1 ? c : -1;
}

/* Read a line with echo and backspace. Returns its length, or -1 if the
 * user pressed Ctrl+C (or there is no keyboard for us). */
int readline(char *buf, int max) {
    int len = 0;
    for (;;) {
        int c = getchar();
        if (c < 0) return -1;
        if (c == 3) { print("^C\n"); return -1; }
        if (c == '\n') { print("\n"); buf[len] = '\0'; return len; }
        if (c == '\b') {
            if (len > 0) { len--; print("\b"); }
        } else if (c >= ' ' && c < 127 && len < max - 1) {
            char ch = (char)c;
            buf[len++] = ch;
            sys_write(STDOUT, &ch, 1);
        }
    }
}

const char *strerror(int32_t err) {
    static const char *names[] = {
        "ok", "bad address", "no such system call", "bad file descriptor",
        "too many open files", "invalid argument", "out of memory",
        "no such file or directory", "already exists", "not a directory",
        "is a directory", "directory not empty", "no space left",
        "I/O error", "file too big", "bad name", "not a program", "busy",
        "network unreachable", "connection refused", "timed out", "interrupted", "not connected",
        "no such device",
    };
    if (err > 0 || -err >= (int32_t)(sizeof names / sizeof names[0])) return "unknown error";
    return names[-err];
}

uint32_t get_cpl(void) {
    uint32_t cs;
    __asm__ volatile ("mov %%cs, %0" : "=r"(cs));
    return cs & 3;                  /* low 2 bits of CS = privilege level */
}
