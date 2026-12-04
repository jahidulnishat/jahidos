/* process.c - start, wait for and clean up user programs.
 *
 * A process is a kernel task (it has a kernel stack for interrupts and
 * system calls) that drops into ring 3 to run a user program. It also
 * gets a 16 KB USER stack: fresh page frames marked user-accessible.
 *
 * The programs themselves live in user/ and are linked into the .user
 * section, the only kernel-image pages ring 3 can reach. There is no
 * filesystem yet, so "loading a program" = picking its entry function.
 * All processes share one address space (identity map); the kernel is
 * protected from them, but they are not protected from each other yet.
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

#define MAX_PROCESSES     4
#define USER_STACK_FRAMES 4                      /* 16 KB */

extern void enter_user_mode(uint32_t eip, uint32_t esp);   /* usermode.asm */

/* The programs (in the user/ folder) and the stub they return into */
extern void hello_main(void), count_main(void), busy_main(void), evil_main(void), hack_main(void);
extern void user_exit_trampoline(void);         /* user/ulib.c: calls exit(0) */

static const struct { const char *name; void (*entry)(void); const char *about; } programs[] = {
    { "hello", hello_main, "say hello from ring 3, show PID and privilege level" },
    { "count", count_main, "count to 10 using the sleep system call" },
    { "busy",  busy_main,  "burn CPU in ring 3 for 3 s (timer preemption)" },
    { "evil",  evil_main,  "try to read kernel memory (gets killed!)" },
    { "hack",  hack_main,  "try the privileged 'cli' instruction (gets killed!)" },
};
#define PROGRAM_COUNT (int)(sizeof programs / sizeof programs[0])

struct process {
    int used, done;
    int task_id;
    int exit_code;
    uint32_t user_stack;                         /* physical == virtual (identity map) */
    void (*entry)(void);
};
static struct process procs[MAX_PROCESSES];

/* on_exit hook: runs when the task exits, crashes or is killed */
static void cleanup(void *arg) {
    struct process *p = arg;
    paging_set_user(p->user_stack, USER_STACK_FRAMES * PAGE_SIZE, 0);   /* back to kernel-only */
    pmm_free_frames(p->user_stack, USER_STACK_FRAMES);
    p->done = 1;
}

/* First code of the new task (still ring 0): jump to the program in ring 3 */
static void process_start(void *arg) {
    struct process *p = arg;
    task_current()->ring = 3;
    uint32_t *sp = (uint32_t *)(p->user_stack + USER_STACK_FRAMES * PAGE_SIZE);
    *--sp = (uint32_t)user_exit_trampoline;      /* where main() "returns" to */
    enter_user_mode((uint32_t)p->entry, (uint32_t)sp);
}

int process_spawn(const char *name) {
    int prog = -1;
    for (int i = 0; i < PROGRAM_COUNT; i++) if (strcmp(name, programs[i].name) == 0) prog = i;
    if (prog < 0) return -1;

    struct process *p = 0;
    for (int i = 0; i < MAX_PROCESSES; i++) if (!procs[i].used) { p = &procs[i]; break; }
    if (!p) return -2;

    uint32_t stack = pmm_alloc_frames(USER_STACK_FRAMES);
    if (!stack) return -2;
    paging_set_user(stack, USER_STACK_FRAMES * PAGE_SIZE, 1);

    memset(p, 0, sizeof *p);
    p->used = 1;
    p->user_stack = stack;
    p->entry = programs[prog].entry;
    p->task_id = task_create(programs[prog].name, process_start, p, cleanup);
    if (p->task_id < 0) {
        paging_set_user(stack, USER_STACK_FRAMES * PAGE_SIZE, 0);
        pmm_free_frames(stack, USER_STACK_FRAMES);
        p->used = 0;
        return -2;
    }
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
    p->used = 0;
    return code;
}

void process_list(void) {
    kprintf("User programs (run in ring 3):\n");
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
    task_exit();                                 /* calls cleanup() */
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
