/* process.h - user programs running in ring 3 */
#ifndef KERNEL_PROCESS_H
#define KERNEL_PROCESS_H
#include "arch/idt.h"
#include "kernel/syscall.h"     /* EXIT_CRASHED, EXIT_KILLED */

/* name: "hello" (cwd, then /bin, then GRUB module) or a path. cwd: the directory it
 * starts in. Returns the task id; -1 unknown; -2 no room/memory; -3 bad ELF */
int  process_spawn(const char *name, const char *args, const char *cwd, int detached);
const char *process_last_error(void);   /* why the last spawn returned -3 */
int  process_wait(int id);              /* wait for it to end (Ctrl+C kills it); exit code */
void process_init(void);                /* hooks Ctrl+C */
void process_list(void);                /* print the available programs */
void process_reap(void);                /* free ended background processes (idle task) */

/* Called from kernel code running on behalf of the current process: */
void process_check_kill(struct registers *r);   /* returning to ring 3: die if killed */
int  process_is_foreground(void);      /* may the current process read the keyboard? */
void process_set_reading(int on);      /* it is blocked in read(STDIN) */
int  process_is_child(int id);         /* a foreground child of the current task? */
int  process_page_fault(uint32_t addr); /* 1 = mapped on demand, retry the instruction */
int32_t process_sbrk(int32_t increment);
int  process_memory_kb(int task_id);    /* -1 if the task is not a process */
struct file **process_files(void);
int  *process_sockets(void);            /* MAX_SOCKETS slots: TCP handle + 1 */     /* MAX_FILES slots: fd 3 = [0] */
char *process_cwd(void);               /* FAT_PATH_MAX bytes */
void process_exit(int code) __attribute__((noreturn));                        /* SYS_EXIT */
void process_crash(struct registers *r, const char *why) __attribute__((noreturn)); /* fault in ring 3 */


#endif
