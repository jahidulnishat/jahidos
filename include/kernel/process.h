/* process.h - user programs running in ring 3 */
#ifndef KERNEL_PROCESS_H
#define KERNEL_PROCESS_H
#include "arch/idt.h"

int  process_spawn(const char *name);   /* task id; -1 unknown program; -2 no room/memory */
int  process_wait(int id);              /* wait for it to end (Esc kills it); exit code */
void process_list(void);                /* print the available programs */

/* Called from kernel code running on behalf of the current process: */
void process_exit(int code) __attribute__((noreturn));                        /* SYS_EXIT */
void process_crash(struct registers *r, const char *why) __attribute__((noreturn)); /* fault in ring 3 */

#define EXIT_CRASHED (-1)
#define EXIT_KILLED  (-2)

#endif
