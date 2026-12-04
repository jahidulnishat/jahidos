/* task.c - kernel threads with a preemptive round-robin scheduler.
 *
 * Every task has its own stack. Switching tasks = saving the stack pointer
 * of the old one and loading the stack pointer of the new one
 * (switch_context in arch/i386/switch.asm).
 *
 * The timer calls task_tick() 100 times a second. After TIME_SLICE ticks
 * the running task is "preempted": we switch to the next READY task,
 * in a circle (round robin). A task can also give up the CPU itself:
 * task_yield(), task_sleep_ms(), task_block() (wait for an event such
 * as a key press) or task_exit().
 *
 * Task 0 is the code that called task_init() (kernel_main -> the shell),
 * running on the boot stack. Task 1 is the idle task: it runs only when
 * nobody else can, halts the CPU and frees the stacks of dead tasks.
 */
#include "kernel/task.h"
#include "kernel/panic.h"
#include "drivers/timer.h"
#include "arch/irq.h"
#include "arch/tss.h"
#include "arch/paging.h"
#include "kernel/process.h"
#include "mm/heap.h"
#include "lib/string.h"

#define TIME_SLICE    2                 /* ticks (20 ms) before we switch */
#define STACK_CANARY  0x57ACC0DEu       /* written at the stack bottom; if it changes: overflow */

extern void switch_context(uint32_t *old_esp, uint32_t new_esp);

static struct task tasks[MAX_TASKS];
static struct task *current;
static struct task *idle;
static int next_id;
static uint32_t slice;

/* ---------------- choosing the next task ---------------- */

static void wake_sleepers(void) {
    uint32_t now = timer_ticks();
    for (int i = 0; i < MAX_TASKS; i++)
        if (tasks[i].state == TASK_SLEEPING && (int32_t)(now - tasks[i].wake_tick) >= 0)
            tasks[i].state = TASK_READY;
}

/* Next READY task after the current one (round robin). If there is none,
 * keep the current task if it can still run, otherwise run idle. */
static struct task *pick_next(void) {
    int start = current - tasks;
    for (int i = 1; i <= MAX_TASKS; i++) {
        struct task *t = &tasks[(start + i) % MAX_TASKS];
        if (t->state == TASK_READY && t != idle) return t;
    }
    if (current->state == TASK_RUNNING) return current;
    return idle;
}

/* Switch to the next task, if it is a different one. Safe with or without
 * interrupts on: we turn them off while touching the task table.
 * Returns 1 if another task ran before we got back here. */
static int schedule(void) {
    uint32_t flags = irq_save();
    wake_sleepers();
    struct task *prev = current, *next = pick_next();

    if (next == prev) {                 /* nobody else: keep going */
        prev->state = TASK_RUNNING;
        irq_restore(flags);
        return 0;
    }
    {
        if (prev->stack && prev->stack[0] != STACK_CANARY)
            panic("task stack overflow (stack canary destroyed)");
        if (prev->state == TASK_RUNNING) prev->state = TASK_READY;
        next->state = TASK_RUNNING;
        current = next;
        /* if `next` is interrupted while in ring 3, the CPU must land on ITS kernel stack */
        if (next->stack) tss_set_kernel_stack((uint32_t)next->stack + TASK_STACK_SIZE);
        /* switch address space (safe here: the kernel part is the same in all of them) */
        paging_switch(next->page_dir);
        slice = 0;
        switch_context(&prev->esp, next->esp);
        /* ...we come back here when `prev` is chosen again */
    }
    irq_restore(flags);
    return 1;
}

/* ---------------- creating and ending tasks ---------------- */

/* Free the stacks of dead tasks. Never called for the running task. */
static void reap(void) {
    uint32_t flags = irq_save();
    for (int i = 0; i < MAX_TASKS; i++) {
        struct task *t = &tasks[i];
        if (t->state == TASK_DEAD && t != current) {
            kfree(t->stack);
            t->stack = 0;
            t->state = TASK_UNUSED;
        }
    }
    irq_restore(flags);
}

/* The first code every new task runs (switch_context "returns" here) */
static void task_start(void) {
    interrupts_enable();                /* we arrive from inside the scheduler with IF=0 */
    current->entry(current->arg);
    task_exit();                        /* the task function returned: it is done */
}

int task_create(const char *name, void (*entry)(void *), void *arg, void (*on_exit)(void *)) {
    reap();
    uint32_t *stack = kmalloc(TASK_STACK_SIZE);
    if (!stack) return -1;

    uint32_t flags = irq_save();
    struct task *t = 0;
    for (int i = 0; i < MAX_TASKS; i++)
        if (tasks[i].state == TASK_UNUSED) { t = &tasks[i]; break; }
    if (!t) { irq_restore(flags); kfree(stack); return -1; }

    memset(t, 0, sizeof *t);
    t->id = next_id++;
    for (int i = 0; i < TASK_NAME_LEN - 1 && name[i]; i++) t->name[i] = name[i];
    t->entry = entry; t->arg = arg; t->on_exit = on_exit;
    t->stack = stack;
    t->page_dir = paging_kernel_directory();   /* a process switches to its own later */
    stack[0] = STACK_CANARY;

    /* Build a stack that looks like the task called switch_context:
     *   [edi esi ebx ebp] [return address = task_start] [fake return for task_start] */
    uint32_t *sp = (uint32_t *)((uint8_t *)stack + TASK_STACK_SIZE);
    *--sp = 0;                          /* task_start never returns */
    *--sp = (uint32_t)task_start;
    for (int i = 0; i < 4; i++) *--sp = 0;   /* ebp, ebx, esi, edi */
    t->esp = (uint32_t)sp;

    t->state = TASK_READY;              /* last: now the scheduler may pick it */
    irq_restore(flags);
    return t->id;
}

void task_exit(void) {
    interrupts_disable();
    if (current->on_exit) current->on_exit(current->arg);
    current->state = TASK_DEAD;         /* idle (or the next task_create) frees the stack */
    schedule();
    panic("task_exit: a dead task was scheduled");
}

/* Kernel threads die at once. A user process may be inside a system call
 * (holding a lock, half-way through a disk write), so it is only MARKED:
 * we wake it if it waits, and it exits as soon as it is about to return
 * to ring 3 (process_check_kill, from the interrupt/syscall exit path). */
int task_kill(int id) {
    if (id == tasks[0].id || (idle && id == idle->id)) return -1;   /* never the shell or idle */
    uint32_t flags = irq_save();
    for (int i = 0; i < MAX_TASKS; i++) {
        struct task *t = &tasks[i];
        if (t->id != id || t->state == TASK_UNUSED || t->state == TASK_DEAD) continue;
        if (t->ring == 3) {
            t->kill_pending = 1;
            if (t->state == TASK_BLOCKED || t->state == TASK_SLEEPING) {
                t->state = TASK_READY;       /* waiters re-check their condition */
                t->wait_chan = 0;
            }
            irq_restore(flags);
            return 0;
        }
        if (t == current) { irq_restore(flags); task_exit(); }
        if (t->on_exit) t->on_exit(t->arg);
        t->state = TASK_DEAD;
        irq_restore(flags);
        return 0;
    }
    irq_restore(flags);
    return -1;
}

/* ---------------- giving up the CPU ---------------- */

void task_yield(void) {
    if (!current) { __asm__ volatile ("hlt"); return; }   /* before task_init */
    /* Nobody else wanted the CPU: sleep until the next interrupt
     * (sti and hlt together, so we cannot miss a wake-up in between). */
    if (!schedule()) __asm__ volatile ("sti; hlt");
}

void task_sleep_ms(uint32_t ms) {
    if (!current) { timer_sleep_ms(ms); return; }
    uint32_t flags = irq_save();
    current->wake_tick = timer_ticks() + (ms * TIMER_HZ + 999) / 1000;
    current->state = TASK_SLEEPING;
    schedule();
    irq_restore(flags);
}

void task_block(void) {
    current->state = TASK_BLOCKED;
    schedule();                         /* runs others until task_unblock(us) */
}

void task_unblock(struct task *t) {
    if (t && t->state == TASK_BLOCKED) { t->state = TASK_READY; t->wait_chan = 0; }
}

void task_wait_on(const void *chan) {
    current->wait_chan = chan;
    current->state = TASK_BLOCKED;
    schedule();                         /* back here after task_wake_all(chan) */
    current->wait_chan = 0;
}

void task_wake_all(const void *chan) {
    uint32_t flags = irq_save();
    for (int i = 0; i < MAX_TASKS; i++)
        if (tasks[i].state == TASK_BLOCKED && tasks[i].wait_chan == chan) {
            tasks[i].state = TASK_READY;
            tasks[i].wait_chan = 0;
        }
    irq_restore(flags);
}

void task_tick(void) {
    if (!current) return;
    current->cpu_ticks++;
    if (++slice >= TIME_SLICE) schedule();
    else {                              /* a sleeper may be due: don't make it wait a whole slice */
        for (int i = 0; i < MAX_TASKS; i++)
            if (tasks[i].state == TASK_SLEEPING && (int32_t)(timer_ticks() - tasks[i].wake_tick) >= 0) {
                schedule();
                break;
            }
    }
}

/* ---------------- setup and info ---------------- */

static void idle_task(void *arg) {
    (void)arg;
    for (;;) {
        reap();
        process_reap();                 /* address spaces of ended background processes */
        task_yield();                   /* halts when there is nothing to do */
    }
}

void task_init(void) {
    uint32_t flags = irq_save();
    struct task *t = &tasks[0];         /* the code running right now */
    t->id = next_id++;
    memcpy(t->name, "shell", 6);
    t->page_dir = paging_kernel_directory();
    t->state = TASK_RUNNING;
    current = t;

    /* still with interrupts off, so `idle` is set before anyone can switch */
    int id = task_create("idle", idle_task, 0, 0);
    if (id < 0) panic("task_init: cannot create the idle task");
    for (int i = 0; i < MAX_TASKS; i++) if (tasks[i].id == id) idle = &tasks[i];
    irq_restore(flags);
}

struct task *task_current(void) { return current; }

int task_alive(int id) {
    for (int i = 0; i < MAX_TASKS; i++)
        if (tasks[i].id == id && tasks[i].state != TASK_UNUSED && tasks[i].state != TASK_DEAD) return 1;
    return 0;
}

const struct task *task_get(int index) {
    return (index >= 0 && index < MAX_TASKS) ? &tasks[index] : 0;
}

const char *task_state_name(enum task_state s) {
    static const char *names[] = { "unused", "ready", "running", "sleeping", "blocked", "dead" };
    return names[s];
}
