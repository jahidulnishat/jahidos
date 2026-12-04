/* ulib.h - the tiny "C library" for user programs (ring 3).
 * User code may NOT call kernel functions: it can only talk to the
 * kernel through system calls (int 0x80). Every program is its own ELF
 * file: user/<name>.c + user/ulib.c, linked with user/user.ld. */
#ifndef USER_ULIB_H
#define USER_ULIB_H
#include <stdint.h>

int32_t  sys_write(const char *text, uint32_t len);
void     sys_exit(int code) __attribute__((noreturn));
void     sys_sleep(uint32_t ms);
int32_t  sys_getpid(void);
uint32_t sys_uptime(void);          /* timer ticks (100 per second) */

void     print(const char *s);
void     print_num(int32_t n);
void     print_hex(uint32_t n);      /* 0x + 8 hex digits */
uint32_t get_cpl(void);             /* current privilege level: 3 in user mode */

int main(void);                     /* every program provides this; return = exit code */

#endif
