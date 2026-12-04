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
 * Programs are ELF files: "hello" is looked for as /bin/hello.elf on the
 * FAT16 disk, then among the files GRUB loaded as modules (see modules.c).
 * "./prog" or "/dir/prog.elf" runs a file from anywhere.
 *
 * Every process also has a current directory and a table of open files
 * (kernel/file.c). exit() saves and closes them; a killed or crashed
 * process loses its unsaved changes.
 */
#include "kernel/ugfx.h"
#include "kernel/process.h"
#include "kernel/task.h"
#include "drivers/keyboard.h"
#include "drivers/vga.h"
#include "arch/paging.h"
#include "arch/irq.h"
#include "mm/pmm.h"
#include "kernel/modules.h"
#include "kernel/elf.h"
#include "fs/fat.h"
#include "fs/path.h"
#include "kernel/file.h"
#include "net/tcp.h"
#include "kernel/syscall.h"
#include "mm/heap.h"
#include "lib/kprintf.h"
#include "lib/string.h"

#define MAX_PROCESSES    8
#define STACK_BOTTOM     (USER_STACK_TOP - USER_STACK_MAX)
#define HEAP_LIMIT       (STACK_BOTTOM - 1024 * 1024)   /* keep a gap: a stack overflow must fault */
#define MAX_PROGRAM_SIZE (1024 * 1024)
#define MAX_ARGS_LEN     128             /* the argument string */
#define MAX_ARGV         16

extern void enter_user_mode(uint32_t eip, uint32_t esp);   /* usermode.asm */

struct process {
    int used, done, detached;
    int task_id;
    int exit_code;
    uint32_t *dir;                               /* the process's page directory */
    uint32_t entry;                              /* from the ELF header */
    uint32_t heap_start, brk;                    /* heap = [heap_start, brk), grown by sbrk */
    uint32_t faults;                             /* pages mapped on demand */
    char cwd[FAT_PATH_MAX];                      /* current directory */
    struct file *files[MAX_FILES];               /* fd 3.. = files[0..] */
    int sockets[MAX_SOCKETS];                    /* TCP handle + 1, 0 = unused */
    int parent;                                  /* task id of whoever started it (0 = kernel shell) */
    volatile int reading_stdin;                  /* blocked in read(0): Ctrl+C becomes a key */
    char argline[FAT_PATH_MAX + MAX_ARGS_LEN];   /* "name arg1 arg2", split in process_start */
};
static struct process procs[MAX_PROCESSES];
static volatile int foreground = -1;             /* task id of the process that owns the keyboard */

static struct process *find(int task_id) {
    for (int i = 0; i < MAX_PROCESSES; i++)
        if (procs[i].used && procs[i].task_id == task_id) return &procs[i];
    return 0;
}

/* Free a finished process. Only called once its task is DEAD and has been
 * switched away from, so its address space is not in use any more. */
static void reclaim(struct process *p) {
    for (int i = 0; i < MAX_FILES; i++)          /* still open: killed or crashed */
        if (p->files[i]) { file_discard(p->files[i]); p->files[i] = 0; }
    for (int i = 0; i < MAX_SOCKETS; i++)        /* forget its connections (we may be the idle task: no waiting) */
        if (p->sockets[i]) { tcp_release(p->sockets[i] - 1); p->sockets[i] = 0; }
    paging_destroy_directory(p->dir);
    p->used = 0;
}

/* on_exit hook: runs when the task exits, crashes or is killed */
static void on_exit(void *arg) {
    struct process *p = arg;
    ugfx_task_ended(p->task_id);                 /* it had the screen: text mode again */
    p->done = 1;
}

/* First code of the new task (ring 0): enter the address space, jump to ring 3 */
static void process_start(void *arg) {
    struct process *p = arg;
    struct task *me = task_current();
    me->ring = 3;
    me->page_dir = p->dir;                       /* the scheduler will keep loading it */
    paging_switch(p->dir);

    /* Build main(argc, argv) on the user stack (we are in the process's
     * address space now, so we can write it directly):
     *   top:  the argument strings  |  argv[0..argc-1], NULL  |  argv, argc, return address
     * _start is an ordinary C function: it finds argc at [esp+4], argv at [esp+8]. */
    char *strings = (char *)(USER_STACK_TOP - sizeof p->argline);
    memcpy(strings, p->argline, sizeof p->argline);
    uint32_t *argv = (uint32_t *)strings - (MAX_ARGV + 1);
    int argc = 0;
    char *s = strings;
    while (*s && argc < MAX_ARGV) {              /* split at spaces; "quoted words" stay whole */
        while (*s == ' ') *s++ = '\0';
        if (!*s) break;
        if (*s == '"') {
            argv[argc++] = (uint32_t)++s;
            while (*s && *s != '"') s++;
            if (*s) *s++ = '\0';
            continue;
        }
        argv[argc++] = (uint32_t)s;
        while (*s && *s != ' ') s++;
    }
    argv[argc] = 0;
    uint32_t *sp = argv;
    *--sp = (uint32_t)argv;
    *--sp = (uint32_t)argc;
    *--sp = 0;                                   /* _start never returns (it calls exit) */
    enter_user_mode(p->entry, (uint32_t)sp);
}

static const char *last_error = "";
const char *process_last_error(void) { return last_error; }

/* Read a whole file from the disk into a new buffer. 0 if it is not there. */
static uint8_t *load_file(const char *path, uint32_t *size) {
    struct fat_file info;
    if (fat_stat(path, &info) != FS_OK || info.is_dir) return 0;
    if (info.size > MAX_PROGRAM_SIZE) { last_error = "program too big"; return 0; }
    uint8_t *buf = kmalloc(info.size ? info.size : 1);
    if (!buf) { last_error = "out of memory"; return 0; }
    int n = fat_read(path, buf, info.size);
    if (n < 0) { kfree(buf); last_error = fat_strerror(n); return 0; }
    *size = (uint32_t)n;
    return buf;
}

/* Find the program, like a Unix shell with PATH=/bin: "hello" ->
 * /bin/hello.elf, else the GRUB module "hello". A name with a '/'
 * ("./hello", "/notes/x.elf") is a path, from the current directory.
 * Returns a buffer with the file (kmalloc'ed if *must_free) or NULL. */
static const uint8_t *find_program(const char *name, const char *cwd, uint32_t *size, int *must_free) {
    char file[FAT_NAME_MAX + 4], path[FAT_PATH_MAX];
    int has_dot = 0, has_slash = 0;
    for (const char *c = path_basename(name); *c; c++) if (*c == '.') has_dot = 1;
    for (const char *c = name; *c; c++) if (*c == '/') has_slash = 1;
    ksnprintf(file, sizeof file, has_dot ? "%s" : "%s.elf", name);
    last_error = "no such program";
    *must_free = 1;

    if (fat_mounted()) {
        uint8_t *buf = 0;
        if (path_resolve(has_slash ? cwd : "/bin", file, path, sizeof path) == 0)
            buf = load_file(path, size);
        if (buf || has_slash) return buf;
    }
    const struct module *m = modules_find(name);
    if (!m) return 0;
    *size = m->size;
    *must_free = 0;
    return (const uint8_t *)m->start;
}

int process_spawn(const char *name, const char *args, const char *cwd, int detached) {
    if (strlen(name) >= FAT_PATH_MAX || strlen(args) >= MAX_ARGS_LEN) { last_error = "name or arguments too long"; return -1; }
    uint32_t size;
    int must_free;
    const uint8_t *image = find_program(name, cwd, &size, &must_free);
    if (!image) return -1;

    struct process *p = 0;
    uint32_t irq = irq_save();
    for (int i = 0; i < MAX_PROCESSES; i++) if (!procs[i].used) { p = &procs[i]; break; }
    if (p) { memset(p, 0, sizeof *p); p->used = 1; }   /* claim the slot */
    irq_restore(irq);
    if (!p) { if (must_free) kfree((void *)image); return -2; }

    p->dir = paging_new_directory();
    if (!p->dir) { p->used = 0; if (must_free) kfree((void *)image); return -2; }
    /* only the top stack page now (argv goes there); the rest comes on demand */
    if (!paging_alloc_user(p->dir, USER_STACK_TOP - PAGE_SIZE, PAGE_SIZE, PAGE_USER | PAGE_WRITE)) {
        reclaim(p);
        if (must_free) kfree((void *)image);
        return -2;
    }
    uint32_t end;
    int err = elf_load(p->dir, image, size, &p->entry, &end);
    p->heap_start = p->brk = (end + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
    if (must_free) kfree((void *)image);
    if (err != ELF_OK) { last_error = elf_strerror(err); reclaim(p); return -3; }

    memcpy(p->cwd, cwd, strlen(cwd) + 1);       /* the program starts where its parent is */
    ksnprintf(p->argline, sizeof p->argline, "%s %s", name, args);
    p->parent = task_current()->id;
    char task_name[TASK_NAME_LEN];
    const char *base = path_basename(name);
    int n = 0;
    while (base[n] && base[n] != '.' && n < TASK_NAME_LEN - 1) { task_name[n] = base[n]; n++; }
    task_name[n] = '\0';
    p->detached = detached;
    p->task_id = task_create(task_name, process_start, p, on_exit);
    if (p->task_id < 0) { reclaim(p); return -2; }
    return p->task_id;
}

/* Wait for a process to end and free it; it owns the keyboard meanwhile
 * (Ctrl+C stops it). Returns its exit code. If the WAITER is a process
 * that gets killed, it gives up early and returns EXIT_KILLED; the child
 * is then freed by process_reap when it ends. */
int process_wait(int id) {
    struct process *p = find(id);
    if (!p) return EXIT_CRASHED;

    int previous = foreground;
    foreground = id;
    struct task *me = task_current();
    while (!p->done && !me->kill_pending) task_sleep_ms(20);
    foreground = previous;
    if (!p->done) return EXIT_KILLED;
    int code = p->exit_code;
    reclaim(p);
    return code;
}

/* Keyboard IRQ, Ctrl+C: stop the foreground process. If it is waiting for
 * a key, it gets the key instead (a shell uses it to cancel the line). */
static int ctrl_c(void) {
    struct process *p = find(foreground);
    if (!p || p->done) return 0;                 /* nobody: the key goes to the kernel shell */
    if (p->reading_stdin) return 0;
    task_kill(p->task_id);
    return 1;
}

static int lazy_map(uint32_t addr);

void process_init(void) {
    kbd_set_ctrl_c_hook(ctrl_c);
    paging_set_lazy_handler(lazy_map);       /* syscalls may touch not-yet-mapped pages */
}

/* Called on the way back to ring 3 (end of a system call or interrupt):
 * this is where a killed process really dies - never in the middle of
 * kernel work. Interrupts may be off here (interrupt gates). */
void process_check_kill(struct registers *r) {
    struct task *me = task_current();
    if ((r->cs & 3) != 3 || !me || !me->kill_pending) return;
    interrupts_enable();
    process_exit(EXIT_KILLED);
}

int process_is_foreground(void) { return task_current()->id == foreground; }

void process_set_reading(int on) { ((struct process *)task_current()->arg)->reading_stdin = on; }

/* SYS_WAIT may only wait for your own foreground children */
int process_is_child(int id) {
    struct process *p = find(id);
    return p && !p->detached && p->parent == task_current()->id;
}

/* Called by the idle task: free background processes that have ended.
 * (Foreground ones are freed by process_wait.) Interrupts off, so this
 * never races with process_spawn picking a slot. */
void process_reap(void) {
    uint32_t flags = irq_save();
    for (int i = 0; i < MAX_PROCESSES; i++) {
        struct process *p = &procs[i];
        /* background ones, and orphans: nobody will ever process_wait for them */
        int orphan = p->parent != 0 && !task_alive(p->parent);
        if (p->used && p->done && (p->detached || orphan)) reclaim(p);
    }
    irq_restore(flags);
}

static void list_elf(const struct fat_file *f, void *ctx) {
    (void)ctx;
    int len = (int)strlen(f->name);
    if (len < 5 || strcmp(f->name + len - 4, ".elf") != 0) return;
    char name[FAT_NAME_MAX];
    memcpy(name, f->name, len - 4);
    name[len - 4] = '\0';
    vga_set_fg(YELLOW);
    kprintf("  %-8s", name);
    vga_set_fg(LIGHT_GREY);
    kprintf("%6u bytes  (/bin/%s)\n", f->size, f->name);
}

void process_list(void) {
    kprintf("User programs (add & to run in the background):\n");
    if (fat_mounted() && fat_list("/bin", list_elf, 0) == FS_OK) return;
    kprintf("No disk - built-in programs loaded by GRUB:\n");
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
    for (int i = 0; i < MAX_FILES; i++)          /* exit saves every open file */
        if (p->files[i]) { file_close(p->files[i]); p->files[i] = 0; }
    for (int i = 0; i < MAX_SOCKETS; i++)        /* ... and closes its connections politely */
        if (p->sockets[i]) { tcp_close(p->sockets[i] - 1); p->sockets[i] = 0; }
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

/* For the system calls: the running process's open files and directory */
struct file **process_files(void) {
    return ((struct process *)task_current()->arg)->files;
}

char *process_cwd(void) {
    return ((struct process *)task_current()->arg)->cwd;
}

/* ---------------- demand paging ---------------- */

/* A user page is missing. If it belongs to the heap or the stack area,
 * give it a fresh zeroed frame now and return 1: the program never knows
 * the page was not there. Anything else (a bad pointer) returns 0. */
static int lazy_map(uint32_t addr) {
    struct task *me = task_current();
    if (!me || me->ring != 3) return 0;
    struct process *p = me->arg;
    uint32_t page = addr & ~(PAGE_SIZE - 1);
    int heap  = page >= p->heap_start && page < p->brk;
    int stack = page >= STACK_BOTTOM && page < USER_STACK_TOP;
    if (!heap && !stack) return 0;
    if (paging_virt_to_phys(p->dir, page)) return 0;       /* present: a real protection fault */
    if (!paging_alloc_user(p->dir, page, PAGE_SIZE, PAGE_USER | PAGE_WRITE)) return 0;   /* no RAM */
    p->faults++;
    return 1;
}

int process_page_fault(uint32_t addr) {
    return lazy_map(addr);
}

/* SYS_SBRK: move the end of the heap by `increment` bytes; returns the
 * old end. Growing costs nothing until the pages are touched. Shrinking
 * gives whole pages back to the PMM. */
int32_t process_sbrk(int32_t increment) {
    struct process *p = task_current()->arg;
    uint32_t old = p->brk, now = old + (uint32_t)increment;
    if (increment > 0 && (now < old || now > HEAP_LIMIT)) return ENOMEM;
    if (increment < 0 && (now > old || now < p->heap_start)) return EINVAL;
    if (increment < 0) {
        uint32_t from = (now + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
        for (uint32_t a = from; a < old; a += PAGE_SIZE) paging_unmap_user(p->dir, a);
    }
    p->brk = now;
    return (int32_t)old;
}

/* For ps: memory of a process in KB (mapped user pages), -1 if not a process */
int process_memory_kb(int task_id) {
    struct process *p = find(task_id);
    return p && !p->done ? (int)(paging_user_pages(p->dir) * 4) : -1;
}

int *process_sockets(void) {
    return ((struct process *)task_current()->arg)->sockets;
}
