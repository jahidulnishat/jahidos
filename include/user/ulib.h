/* ulib.h - the tiny "C library" for user programs (ring 3).
 * User code may NOT call kernel functions: it can only talk to the
 * kernel through system calls (int 0x80). Everything here lives in the
 * .user section, so ring 3 is allowed to run it. */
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
uint32_t get_cpl(void);             /* current privilege level: 3 in user mode */

#endif
