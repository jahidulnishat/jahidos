/* process.c - start, wait for and clean up user programs.
 *
 * A process = a kernel task (with a kernel stack for interrupts and system
 * calls) + its OWN address space (page directory) + a program running in
 * ring 3. Its private user space (1-3 GB) holds:
 *   from 0x40000000                 the program, copied from its ELF file
 *   just below USER_STACK_TOP       a 16 KB user stack
 * Another process uses the same virtual addresses but gets different
 * physical frames: processes cannot see each other's memory.
 *
 * Programs are ELF files that GRUB loaded as modules (see modules.c).
 */
#include "kernel/process.h"
#include "kernel/task.h"
#include "drivers/keyboard.h"
#include "drivers/vga.h"
#include "arch/paging.h"
#include "arch/irq.h"
#include "mm/pmm.h"
#include "kernel/modules.h"
#include "kernel/elf.h"
#include "lib/kprintf.h"
#include "lib/string.h"

#define MAX_PROCESSES    8
#define USER_STACK_SIZE  (16 * 1024)

extern void enter_user_mode(uint32_t eip, uint32_t esp);   /* usermode.asm */

struct process {
    int used, done, detached;
    int task_id;
    int exit_code;
    uint32_t *dir;                               /* the process's page directory */
    uint32_t entry;                              /* from the ELF header */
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

    /* _start never returns (it calls exit), so the stack starts empty */
    enter_user_mode(p->entry, USER_STACK_TOP - 16);
}

static int last_elf_error;
const char *process_last_error(void) { return elf_strerror(last_elf_error); }

int process_spawn(const char *name, int detached) {
    const struct module *m = modules_find(name);
    if (!m) return -1;

    struct process *p = 0;
    uint32_t irq = irq_save();
    for (int i = 0; i < MAX_PROCESSES; i++) if (!procs[i].used) { p = &procs[i]; break; }
    if (p) { memset(p, 0, sizeof *p); p->used = 1; }   /* claim the slot */
    irq_restore(irq);
    if (!p) return -2;

    p->dir = paging_new_directory();
    if (!p->dir) { p->used = 0; return -2; }
    if (!paging_alloc_user(p->dir, USER_STACK_TOP - USER_STACK_SIZE, USER_STACK_SIZE,
                           PAGE_USER | PAGE_WRITE)) {
        reclaim(p);
        return -2;
    }
    last_elf_error = elf_load(p->dir, (const uint8_t *)m->start, m->size, &p->entry);
    if (last_elf_error != ELF_OK) { reclaim(p); return -3; }

    p->detached = detached;
    p->task_id = task_create(m->name, process_start, p, on_exit);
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
    kprintf("User programs (ELF files loaded by GRUB; add & to run in the background):\n");
    for (int i = 0; i < modules_count(); i++) {
        const struct module *m = modules_get(i);
        vga_set_fg(YELLOW);
        kprintf("  %-8s", m->name);
        vga_set_fg(LIGHT_GREY);
        kprintf("%6u bytes at 0x%08X\n", m->size, m->start);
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
