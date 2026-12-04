/* syscall.h - system call numbers (shared by the kernel and user/ulib.c)
 *
 * A user program puts the number in EAX and the arguments in EBX, ECX,
 * EDX, then executes `int 0x80`. The result comes back in EAX.
 */
#ifndef KERNEL_SYSCALL_H
#define KERNEL_SYSCALL_H

#define SYS_EXIT    0     /* exit(code)                     never returns  */
#define SYS_WRITE   1     /* write(text, length)            bytes, or -1   */
#define SYS_SLEEP   2     /* sleep(milliseconds)            0              */
#define SYS_GETPID  3     /* getpid()                       task id        */
#define SYS_UPTIME  4     /* uptime()                       timer ticks    */
#define SYS_COUNT   5

#define EFAULT      (-1)  /* bad pointer: memory the program may not touch */
#define ENOSYS      (-2)  /* no such system call */

#ifndef USER_CODE
#include "arch/idt.h"
void syscall_handler(struct registers *r);   /* called from isr.c for int 0x80 */
#endif

#endif
