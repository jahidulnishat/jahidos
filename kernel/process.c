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
#include "kernel/syscall.h"
#include "mm/heap.h"
#include "lib/kprintf.h"
#include "lib/string.h"

#define MAX_PROCESSES    8
#define USER_STACK_SIZE  (16 * 1024)
#define MAX_PROGRAM_SIZE (1024 * 1024)

extern void enter_user_mode(uint32_t eip, uint32_t esp);   /* usermode.asm */

struct process {
    int used, done, detached;
    int task_id;
    int exit_code;
    uint32_t *dir;                               /* the process's page directory */
    uint32_t entry;                              /* from the ELF header */
    char cwd[FAT_PATH_MAX];                      /* current directory */
    struct file *files[MAX_FILES];               /* fd 3.. = files[0..] */
};
static struct process procs[MAX_PROCESSES];

/* Free a finished process. Only called once its task is DEAD and has been
 * switched away from, so its address space is not in use any more. */
static void reclaim(struct process *p) {
    for (int i = 0; i < MAX_FILES; i++)          /* still open: killed or crashed */
        if (p->files[i]) { file_discard(p->files[i]); p->files[i] = 0; }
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

int process_spawn(const char *name, const char *cwd, int detached) {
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
    if (!paging_alloc_user(p->dir, USER_STACK_TOP - USER_STACK_SIZE, USER_STACK_SIZE,
                           PAGE_USER | PAGE_WRITE)) {
        reclaim(p);
        if (must_free) kfree((void *)image);
        return -2;
    }
    int err = elf_load(p->dir, image, size, &p->entry);
    if (must_free) kfree((void *)image);
    if (err != ELF_OK) { last_error = elf_strerror(err); reclaim(p); return -3; }

    memcpy(p->cwd, cwd, strlen(cwd) + 1);       /* the program starts where its parent is */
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
