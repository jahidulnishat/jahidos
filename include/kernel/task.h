/* task.h - kernel threads and the round-robin scheduler */
#ifndef KERNEL_TASK_H
#define KERNEL_TASK_H
#include <stdint.h>

#define MAX_TASKS        16
#define TASK_STACK_SIZE  8192
#define TASK_NAME_LEN    16

enum task_state { TASK_UNUSED, TASK_READY, TASK_RUNNING, TASK_SLEEPING, TASK_BLOCKED, TASK_DEAD };

struct task {
    int      id;
    char     name[TASK_NAME_LEN];
    enum task_state state;
    uint32_t esp;                    /* saved stack pointer while not running   */
    uint32_t *stack;                 /* bottom of the kmalloc'ed stack (or NULL) */
    uint32_t wake_tick;              /* when SLEEPING: wake up at this tick      */
    uint32_t cpu_ticks;              /* timer ticks spent running                */
    uint8_t  ring;                   /* 0 = kernel thread, 3 = user process      */
    uint32_t *page_dir;              /* address space (kernel directory, or the process's own) */
    const void *wait_chan;           /* BLOCKED in task_wait_on: what we wait for */
    volatile int kill_pending;       /* ring 3: die when returning to user mode */
    void   (*entry)(void *arg);
    void    *arg;
    void   (*on_exit)(void *arg);    /* optional cleanup when it exits/is killed */
};

void task_init(void);                /* the caller becomes task 0 ("shell") */
int  task_create(const char *name, void (*entry)(void *), void *arg,
                 void (*on_exit)(void *));          /* returns the id, or -1 */
int  task_kill(int id);              /* 0 = ok, -1 = no such task / not allowed */
void task_exit(void) __attribute__((noreturn));
void task_yield(void);               /* let others run; sleeps the CPU if nobody else can */
void task_sleep_ms(uint32_t ms);
void task_block(void);               /* wait until someone calls task_unblock (call with IF=0) */
void task_unblock(struct task *t);   /* safe from an interrupt handler */

/* Wait channels (like Unix sleep/wakeup): block until someone wakes `chan`.
 * Call task_wait_on with interrupts OFF, after checking the condition,
 * and check it again when you wake up. */
void task_wait_on(const void *chan);
void task_wake_all(const void *chan);
void task_tick(void);                /* called by the timer IRQ: preemption */

int task_alive(int id);                 /* 1 if the task exists and is not dead */
struct task *task_current(void);
const struct task *task_get(int index);   /* for `ps`: slot 0..MAX_TASKS-1 */
const char *task_state_name(enum task_state s);

#endif
