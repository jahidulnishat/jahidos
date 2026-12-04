/* ulib.h - the tiny "C library" for user programs (ring 3).
 * User code may NOT call kernel functions: it can only talk to the
 * kernel through system calls (int 0x80). Every program is its own ELF
 * file: user/<name>.c + user/ulib.c, linked with user/user.ld. */
#ifndef USER_ULIB_H
#define USER_ULIB_H
#include <stdint.h>
#include <stddef.h>
#define USER_CODE
#include "kernel/syscall.h"      /* SYS_*, O_*, E*, struct dirinfo */

/* ---- system calls (negative result = an E* error) ---- */
void     sys_exit(int code) __attribute__((noreturn));
int32_t  sys_write(int fd, const void *buf, uint32_t len);
int32_t  sys_read(int fd, void *buf, uint32_t len);
void     sys_sleep(uint32_t ms);
int32_t  sys_getpid(void);
uint32_t sys_uptime(void);          /* timer ticks (100 per second) */
int32_t  sys_open(const char *path, int flags);   /* fd >= 3 */
int32_t  sys_close(int fd);         /* saves the file if it changed */
int32_t  sys_seek(int fd, uint32_t pos);
int32_t  sys_readdir(const char *dir, uint32_t index, struct dirinfo *out);   /* 1, or 0 at the end */
int32_t  sys_stat(const char *path, struct dirinfo *out);
int32_t  sys_mkdir(const char *path);
int32_t  sys_unlink(const char *path);
int32_t  sys_chdir(const char *path);
int32_t  sys_getcwd(char *buf, uint32_t size);
int32_t  sys_spawn(const char *program, const char *args, int flags);   /* pid */
int32_t  sys_wait(int32_t pid);     /* exit code (EXIT_KILLED after Ctrl+C) */
void    *sys_sbrk(int32_t increment);   /* old end of the heap, or (void *)-1 */
int32_t  sys_meminfo(void);         /* KB of memory mapped for this process */
int32_t  sys_resolve(const char *name, uint32_t *ip);   /* DNS: name or "1.2.3.4" -> ip */
int32_t  sys_connect(uint32_t ip, uint16_t port);       /* TCP: socket number */
int32_t  sys_send(int sd, const void *buf, uint32_t len);
int32_t  sys_recv(int sd, void *buf, uint32_t len);     /* 0 = the other side closed */
int32_t  sys_sclose(int sd);
int32_t  sys_gfx_open(int w, int h, struct gfxinfo *info);   /* graphics mode; the screen is mapped for you */
int32_t  sys_gfx_close(void);                    /* back to text (exit does it too) */
int32_t  sys_mouse(struct mouseinfo *m);
int32_t  sys_getkey(void);                       /* 0 = no key waiting */

/* ---- memory: a heap on top of sbrk (pages arrive on first touch) ---- */
void    *malloc(size_t size);       /* 16-byte aligned, 0 if out of memory */
void     free(void *ptr);

/* ---- helpers ---- */
void     print(const char *s);
void     print_num(int32_t n);
void     print_hex(uint32_t n);      /* 0x + 8 hex digits */
void     print_padded(const char *s, int width);   /* left-aligned in `width` columns */
void     print_num_padded(int32_t n, int width);   /* right-aligned */
int      getchar(void);             /* one key from the keyboard (waits); -1 = none */
int      readline(char *buf, int max);   /* with echo + backspace; -1 on Ctrl+C */
int      atoi(const char *s);
int      strncmp(const char *a, const char *b, size_t n);
const char *strerror(int32_t err);   /* "no such file or directory" */
uint32_t get_cpl(void);             /* current privilege level: 3 in user mode */

size_t strlen(const char *s);
int    strcmp(const char *a, const char *b);
void  *memcpy(void *dst, const void *src, size_t n);
void  *memset(void *dst, int c, size_t n);

/* Every program provides main; argv[0] is the program name. return = exit code */
int main(int argc, char **argv);

#endif
