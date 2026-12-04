/* process.c - start, wait for and clean up user programs.
 *
 * A process = a kernel task (with a kernel stack for interrupts and system
 * calls) + its OWN address space (page directory) + a program running in
 * ring 3. In its private user space (1-3 GB) it gets:
 *   USER_SPACE_START (0x40000000)   one private data page
 *   just below USER_STACK_TOP       a 16 KB user stack
 * Another process uses the same virtual addresses but gets different
 * physical frames: processes cannot see each other's memory.
 *
 * The program code itself (the built-in programs in the .user section)
 * is still shared and lives in kernel space.
 */
#include "kernel/process.h"
#include "kernel/task.h"
#include "drivers/keyboard.h"
#include "drivers/vga.h"
#include "arch/paging.h"
#include "arch/irq.h"
#include "mm/pmm.h"
#include "lib/kprintf.h"
#include "lib/string.h"

#define MAX_PROCESSES    8
#define USER_STACK_SIZE  (16 * 1024)
#define USER_DATA_PAGE   USER_SPACE_START

extern void enter_user_mode(uint32_t eip, uint32_t esp);   /* usermode.asm */

/* The programs (in the user/ folder) and the stub they return into */
extern void hello_main(void), count_main(void), busy_main(void), evil_main(void),
            hack_main(void), secret_main(void);
extern void user_exit_trampoline(void);         /* user/ulib.c: calls exit(0) */

static const struct { const char *name; void (*entry)(void); const char *about; } programs[] = {
    { "hello",  hello_main,  "say hello from ring 3, show PID and privilege level" },
    { "count",  count_main,  "count to 10 using the sleep system call" },
    { "busy",   busy_main,   "burn CPU in ring 3 for 3 s (timer preemption)" },
    { "secret", secret_main, "keep a secret in private memory (run several with &)" },
    { "evil",   evil_main,   "try to read kernel memory (gets killed!)" },
    { "hack",   hack_main,   "try the privileged 'cli' instruction (gets killed!)" },
};
#define PROGRAM_COUNT (int)(sizeof programs / sizeof programs[0])

struct process {
    int used, done, detached;
    int task_id;
    int exit_code;
    uint32_t *dir;                               /* the process's page directory */
    void (*entry)(void);
};
static struct process procs[MAX_PROCESSES];

/* Free a finished process. Only called once its task is DEAD and has been
 * switched away from, so its address space is not in use any more. */
static void reclaim(struct process *p) {
    paging_destroy_directory(p->dir);
    p->used = 0;
}

/* on_exit hook: runs when the task exits, crashes or is killed */
static void on_exit(void *arg) {
    ((struct process *)arg)->done = 1;
}

/* First code of the new task (ring 0): enter the address space, jump to ring 3 */
static void process_start(void *arg) {
    struct process *p = arg;
    struct task *me = task_current();
    me->ring = 3;
    me->page_dir = p->dir;                       /* the scheduler will keep loading it */
    paging_switch(p->dir);

    uint32_t *sp = (uint32_t *)USER_STACK_TOP;   /* now mapped: we are in our own space */
    *--sp = (uint32_t)user_exit_trampoline;      /* where main() "returns" to */
    enter_user_mode((uint32_t)p->entry, (uint32_t)sp);
}

int process_spawn(const char *name, int detached) {
    int prog = -1;
    for (int i = 0; i < PROGRAM_COUNT; i++) if (strcmp(name, programs[i].name) == 0) prog = i;
    if (prog < 0) return -1;

    struct process *p = 0;
    uint32_t irq = irq_save();
    for (int i = 0; i < MAX_PROCESSES; i++) if (!procs[i].used) { p = &procs[i]; break; }
    if (p) { memset(p, 0, sizeof *p); p->used = 1; }   /* claim the slot */
    irq_restore(irq);
    if (!p) return -2;

    p->dir = paging_new_directory();
    if (!p->dir) { p->used = 0; return -2; }
    uint32_t flags = PAGE_USER | PAGE_WRITE;
    if (!paging_alloc_user(p->dir, USER_STACK_TOP - USER_STACK_SIZE, USER_STACK_SIZE, flags) ||
        !paging_alloc_user(p->dir, USER_DATA_PAGE, PAGE_SIZE, flags)) {
        reclaim(p);
        return -2;
    }

    p->detached = detached;
    p->entry = programs[prog].entry;
    p->task_id = task_create(programs[prog].name, process_start, p, on_exit);
    if (p->task_id < 0) { reclaim(p); return -2; }
    return p->task_id;
}

int process_wait(int id) {
    struct process *p = 0;
    for (int i = 0; i < MAX_PROCESSES; i++) if (procs[i].used && procs[i].task_id == id) p = &procs[i];
    if (!p) return EXIT_CRASHED;

    while (!p->done) {
        if (kbd_poll() == KEY_ESC && task_kill(id) == 0) p->exit_code = EXIT_KILLED;
        task_sleep_ms(20);
    }
    int code = p->exit_code;
    reclaim(p);
    return code;
}

/* Called by the idle task: free background processes that have ended.
 * (Foreground ones are freed by process_wait.) Interrupts off, so this
 * never races with process_spawn picking a slot. */
void process_reap(void) {
    uint32_t flags = irq_save();
    for (int i = 0; i < MAX_PROCESSES; i++)
        if (procs[i].used && procs[i].done && procs[i].detached) reclaim(&procs[i]);
    irq_restore(flags);
}

void process_list(void) {
    kprintf("User programs (run in ring 3, add & to run in the background):\n");
    for (int i = 0; i < PROGRAM_COUNT; i++) {
        vga_set_fg(YELLOW);
        kprintf("  %-8s", programs[i].name);
        vga_set_fg(LIGHT_GREY);
        kprintf("%s\n", programs[i].about);
    }
}

void process_exit(int code) {
    struct process *p = task_current()->arg;
    p->exit_code = code;
    task_exit();                                 /* calls on_exit() */
}

void process_crash(struct registers *r, const char *why) {
    struct process *p = task_current()->arg;
    uint8_t old = vga_get_color();
    vga_set_fg(LIGHT_RED);
    kprintf("\n[process %d '%s' killed: %s at EIP=0x%08X", task_current()->id,
            task_current()->name, why, r->eip);
    if (r->int_no == 14) {                       /* page fault: show the address */
        uint32_t cr2;
        __asm__ volatile ("mov %%cr2, %0" : "=r"(cr2));
        kprintf(", address 0x%08X", cr2);
    }
    kprintf("]\n");
    vga_set_color_raw(old);
    klog("process %d crashed: %s eip=0x%08X\n", task_current()->id, why, r->eip);
    p->exit_code = EXIT_CRASHED;
    task_exit();
}
