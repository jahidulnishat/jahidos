/* syscall.c - the doors from user programs into the kernel.
 *
 * A user program cannot call kernel functions directly (those pages are
 * supervisor-only). Instead it executes `int 0x80`. The CPU switches to
 * ring 0 and the kernel stack, and we land here with the program's
 * registers. We NEVER trust pointers from user code: every buffer is
 * checked with paging_user_can_access() before the kernel touches it.
 */
#include "kernel/syscall.h"
#include "kernel/process.h"
#include "kernel/task.h"
#include "drivers/vga.h"
#include "drivers/timer.h"
#include "arch/paging.h"
#include "lib/kprintf.h"

#define MAX_WRITE 1024

static int32_t sys_write(const char *text, uint32_t len) {
    if (len > MAX_WRITE) len = MAX_WRITE;
    if (!paging_user_can_access((uint32_t)text, len)) return EFAULT;
    console_lock();                      /* the whole text in one piece */
    for (uint32_t i = 0; i < len; i++) vga_putc(text[i]);
    console_unlock();
    return (int32_t)len;
}

void syscall_handler(struct registers *r) {
    int32_t ret;
    switch (r->eax) {
    case SYS_EXIT:   process_exit((int)r->ebx);                       /* no return */
    case SYS_WRITE:  ret = sys_write((const char *)r->ebx, r->ecx);    break;
    case SYS_SLEEP:  task_sleep_ms(r->ebx); ret = 0;                   break;
    case SYS_GETPID: ret = task_current()->id;                         break;
    case SYS_UPTIME: ret = (int32_t)timer_ticks();                     break;
    default:         ret = ENOSYS;
    }
    r->eax = (uint32_t)ret;              /* popa in isr_common puts it back in EAX */
}
