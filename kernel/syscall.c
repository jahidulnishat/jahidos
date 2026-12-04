/* syscall.c - the doors from user programs into the kernel.
 *
 * A user program cannot call kernel functions directly (those pages are
 * supervisor-only). Instead it executes `int 0x80`. The CPU switches to
 * ring 0 and the kernel stack, and we land here with the program's
 * registers. We NEVER trust pointers from user code: every buffer is
 * checked with paging_user_can_access() (or _can_write() if the kernel
 * writes into it) before the kernel touches it, and strings are copied
 * into kernel memory first.
 */
#include "kernel/syscall.h"
#include "kernel/process.h"
#include "kernel/task.h"
#include "kernel/file.h"
#include "drivers/vga.h"
#include "drivers/keyboard.h"
#include "drivers/timer.h"
#include "arch/paging.h"
#include "arch/irq.h"
#include "fs/fat.h"
#include "fs/path.h"
#include "net/net.h"
#include "net/dns.h"
#include "net/tcp.h"
#include "kernel/ugfx.h"
#include "drivers/mouse.h"
#include "lib/kprintf.h"
#include "lib/string.h"

#define MAX_CONSOLE_WRITE 4096
#define MAX_IO            (64 * 1024)   /* largest read/write in one call */

/* FS_* errors -> the E* numbers user programs see */
static int32_t fs_errno(int err) {
    switch (err) {
    case FS_OK:          return 0;
    case FS_NOT_FOUND:   return ENOENT;
    case FS_BAD_NAME:    return ENAME;
    case FS_DISK_FULL:
    case FS_DIR_FULL:    return ENOSPC;
    case FS_TOO_BIG:     return EFBIG;
    case FS_NO_MEMORY:   return ENOMEM;
    case FS_NOT_DIR:     return ENOTDIR;
    case FS_IS_DIR:      return EISDIR;
    case FS_NOT_EMPTY:   return ENOTEMPTY;
    case FS_EXISTS:      return EEXIST;
    default:             return EIO;          /* not mounted, I/O error */
    }
}

/* Copy a user string into dst (max bytes with the '\0'): length, EFAULT or ENAME */
static int32_t copy_string(uint32_t src, char *dst, int max) {
    for (int i = 0; i < max; i++) {
        if (!paging_user_can_access(src + (uint32_t)i, 1)) return EFAULT;
        dst[i] = ((const char *)src)[i];
        if (!dst[i]) return i;
    }
    return ENAME;                               /* no '\0': too long */
}

/* A user path -> a clean absolute path, from the process's current directory */
static int32_t user_path(uint32_t src, char out[FAT_PATH_MAX]) {
    char raw[FAT_PATH_MAX];
    int32_t n = copy_string(src, raw, sizeof raw);
    if (n < 0) return n;
    if (n == 0) return ENOENT;
    return path_resolve(process_cwd(), raw, out, FAT_PATH_MAX) < 0 ? ENAME : 0;
}

/* fd -> open file of this process, or 0 */
static struct file *fd_file(uint32_t fd) {
    if (fd < 3 || fd >= 3 + MAX_FILES) return 0;
    return process_files()[fd - 3];
}

static int32_t sys_write(uint32_t fd, uint32_t buf, uint32_t len) {
    if (fd == STDOUT || fd == STDERR) {
        if (len > MAX_CONSOLE_WRITE) len = MAX_CONSOLE_WRITE;
        if (!paging_user_can_access(buf, len)) return EFAULT;
        console_lock();                         /* the whole text in one piece */
        for (uint32_t i = 0; i < len; i++) vga_putc(((const char *)buf)[i]);
        console_unlock();
        return (int32_t)len;
    }
    struct file *f = fd_file(fd);
    if (!f) return EBADF;
    if (len > MAX_IO) len = MAX_IO;
    if (!paging_user_can_access(buf, len)) return EFAULT;
    int n = file_write(f, (const void *)buf, len);
    return n == FS_BAD_NAME ? EBADF : n < 0 ? fs_errno(n) : n;
}

/* Keyboard: wait for at least one key, then take what else is waiting.
 * Raw: no echo, no line editing (ulib's readline() does that). Only the
 * foreground process may read; the others get end-of-file. */
static int32_t read_keyboard(uint8_t *buf, uint32_t len) {
    if (!process_is_foreground() || len == 0) return 0;
    process_set_reading(1);
    int c = kbd_getchar();                      /* -1: we are being killed */
    process_set_reading(0);
    if (c < 0) return 0;
    uint32_t n = 0;
    buf[n++] = (uint8_t)c;
    while (n < len && (c = kbd_poll()) >= 0) buf[n++] = (uint8_t)c;
    return (int32_t)n;
}

static int32_t sys_read(uint32_t fd, uint32_t buf, uint32_t len) {
    if (fd == STDIN) {
        if (!paging_user_can_write(buf, len)) return EFAULT;
        return read_keyboard((uint8_t *)buf, len);
    }
    struct file *f = fd_file(fd);
    if (!f) return EBADF;
    if (len > MAX_IO) len = MAX_IO;
    if (!paging_user_can_write(buf, len)) return EFAULT;
    int n = file_read(f, (void *)buf, len);
    return n == FS_BAD_NAME ? EBADF : n;
}

static int32_t sys_open(uint32_t upath, uint32_t flags) {
    char path[FAT_PATH_MAX];
    int32_t err = user_path(upath, path);
    if (err < 0) return err;
    if (!(flags & (O_READ | O_WRITE)) || flags >= 32) return EINVAL;
    struct file **files = process_files();
    int slot = -1;
    for (int i = 0; i < MAX_FILES && slot < 0; i++) if (!files[i]) slot = i;
    if (slot < 0) return EMFILE;
    struct file *f;
    int e = file_open(path, (int)flags, &f);
    if (e < 0) return fs_errno(e);
    files[slot] = f;
    return slot + 3;
}

static int32_t sys_close(uint32_t fd) {
    struct file *f = fd_file(fd);
    if (!f) return EBADF;
    process_files()[fd - 3] = 0;
    return fs_errno(file_close(f));
}

static int32_t sys_seek(uint32_t fd, uint32_t pos) {
    struct file *f = fd_file(fd);
    if (!f) return EBADF;
    int n = file_seek(f, pos);
    return n < 0 ? fs_errno(n) : n;
}

static void to_dirinfo(const struct fat_file *f, struct dirinfo *d) {
    memcpy(d->name, f->name, sizeof d->name);
    d->name[sizeof d->name - 1] = '\0';
    d->size = f->size;
    d->is_dir = f->is_dir;
}

static int32_t sys_stat(uint32_t upath, uint32_t uinfo) {
    char path[FAT_PATH_MAX];
    int32_t err = user_path(upath, path);
    if (err < 0) return err;
    if (!paging_user_can_write(uinfo, sizeof(struct dirinfo))) return EFAULT;
    struct fat_file f;
    int e = fat_stat(path, &f);
    if (e < 0) return fs_errno(e);
    to_dirinfo(&f, (struct dirinfo *)uinfo);
    return 0;
}

/* readdir: find entry number `index` (the FS has no cursor; simple is fine) */
struct readdir_ctx { uint32_t want, at; struct fat_file found; int got; };
static void readdir_one(const struct fat_file *f, void *arg) {
    struct readdir_ctx *c = arg;
    if (c->at++ == c->want) { c->found = *f; c->got = 1; }
}

static int32_t sys_readdir(uint32_t upath, uint32_t index, uint32_t uinfo) {
    char path[FAT_PATH_MAX];
    int32_t err = user_path(upath, path);
    if (err < 0) return err;
    if (!paging_user_can_write(uinfo, sizeof(struct dirinfo))) return EFAULT;
    struct readdir_ctx c;
    memset(&c, 0, sizeof c);
    c.want = index;
    int e = fat_list(path, readdir_one, &c);
    if (e < 0) return fs_errno(e);
    if (!c.got) return 0;
    to_dirinfo(&c.found, (struct dirinfo *)uinfo);
    return 1;
}

static int32_t sys_path_op(uint32_t upath, int (*op)(const char *)) {
    char path[FAT_PATH_MAX];
    int32_t err = user_path(upath, path);
    if (err < 0) return err;
    return fs_errno(op(path));
}

static int32_t sys_chdir(uint32_t upath) {
    char path[FAT_PATH_MAX];
    int32_t err = user_path(upath, path);
    if (err < 0) return err;
    struct fat_file f;
    int e = fat_stat(path, &f);
    if (e < 0) return fs_errno(e);
    if (!f.is_dir) return ENOTDIR;
    memcpy(process_cwd(), path, strlen(path) + 1);
    return 0;
}

static int32_t sys_getcwd(uint32_t buf, uint32_t size) {
    const char *cwd = process_cwd();
    uint32_t n = (uint32_t)strlen(cwd);
    if (size < n + 1) return EINVAL;
    if (!paging_user_can_write(buf, n + 1)) return EFAULT;
    memcpy((void *)buf, cwd, n + 1);
    return (int32_t)n;
}

static int32_t sys_spawn(uint32_t uname, uint32_t uargs, uint32_t flags) {
    char name[FAT_PATH_MAX], args[128] = "";
    int32_t n = copy_string(uname, name, sizeof name);
    if (n < 0) return n;
    if (uargs && (n = copy_string(uargs, args, sizeof args)) < 0) return n;
    int id = process_spawn(name, args, process_cwd(), (flags & SPAWN_BACKGROUND) != 0);
    if (id == -1) return ENOENT;
    if (id == -2) return EBUSY;
    if (id == -3) return ENOEXEC;
    return id;
}

static int32_t sys_wait(uint32_t id) {
    if (!process_is_child((int)id)) return EINVAL;
    return process_wait((int)id);
}

/* ---- network ---- */

static int32_t tcp_errno(int err) {
    switch (err) {
    case TCP_ERR_NOROUTE: return ENETUNREACH;
    case TCP_ERR_REFUSED: return ECONNREFUSED;
    case TCP_ERR_TIMEOUT: return ETIMEDOUT;
    case TCP_ERR_FULL:    return EBUSY;
    case TCP_ERR_INTR:    return EINTR;
    default:              return ENOTCONN;
    }
}

static int32_t sys_resolve(uint32_t uname, uint32_t uip) {
    char name[256];
    int32_t n = copy_string(uname, name, sizeof name);
    if (n < 0) return n;
    if (!paging_user_can_write(uip, 4)) return EFAULT;
    if (!net_up() || !net_cfg.ip) return ENETUNREACH;
    uint32_t ip;
    if (dns_resolve(name, &ip) < 0) return ENOENT;
    *(uint32_t *)uip = ip;
    return 0;
}

static int32_t sys_connect(uint32_t ip, uint32_t port) {
    if (port == 0 || port > 65535) return EINVAL;
    if (!net_up() || !net_cfg.ip) return ENETUNREACH;
    int *socks = process_sockets();
    int slot = -1;
    for (int i = 0; i < MAX_SOCKETS && slot < 0; i++) if (!socks[i]) slot = i;
    if (slot < 0) return EMFILE;
    int h = tcp_connect(ip, (uint16_t)port);
    if (h < 0) return tcp_errno(h);
    socks[slot] = h + 1;
    return slot;
}

static int sock_handle(uint32_t sd) {           /* -1 if not an open socket */
    if (sd >= MAX_SOCKETS) return -1;
    return process_sockets()[sd] - 1;
}

static int32_t sys_send(uint32_t sd, uint32_t buf, uint32_t len) {
    int h = sock_handle(sd);
    if (h < 0) return EBADF;
    if (len > MAX_IO) len = MAX_IO;
    if (!paging_user_can_access(buf, len)) return EFAULT;
    int n = tcp_send(h, (const void *)buf, len);
    return n < 0 ? tcp_errno(n) : n;
}

static int32_t sys_recv(uint32_t sd, uint32_t buf, uint32_t len) {
    int h = sock_handle(sd);
    if (h < 0) return EBADF;
    if (len > MAX_IO) len = MAX_IO;
    if (!paging_user_can_write(buf, len)) return EFAULT;
    int n = tcp_recv(h, (void *)buf, len, 30000);
    return n < 0 ? tcp_errno(n) : n;
}

static int32_t sys_sclose(uint32_t sd) {
    int h = sock_handle(sd);
    if (h < 0) return EBADF;
    process_sockets()[sd] = 0;
    int r = tcp_close(h);
    return r < 0 ? tcp_errno(r) : 0;
}

/* Mouse and keyboard for programs that draw (they cannot block in read):
 * only the foreground program gets the keys. */
static int32_t sys_mouse(uint32_t m) {
    if (!paging_user_can_write(m, sizeof(struct mouseinfo))) return EFAULT;
    struct mouseinfo *mi = (struct mouseinfo *)m;
    int x, y, b;
    mouse_get(&x, &y, &b);
    mi->x = x;
    mi->y = y;
    mi->buttons = b;
    return 0;
}

static int32_t sys_getkey(void) {
    if (!process_is_foreground()) return 0;
    int c = kbd_poll();
    return c < 0 ? 0 : c;
}

void syscall_handler(struct registers *r) {
    /* int 0x80 is an interrupt gate (IF=0). System calls may take a while
     * (disk), so let the timer and keyboard in: the kernel is preemptible. */
    interrupts_enable();
    int32_t ret;
    switch (r->eax) {
    case SYS_EXIT:    process_exit((int)r->ebx);                       /* no return */
    case SYS_WRITE:   ret = sys_write(r->ebx, r->ecx, r->edx);         break;
    case SYS_SLEEP:   task_sleep_ms(r->ebx); ret = 0;                  break;
    case SYS_GETPID:  ret = task_current()->id;                        break;
    case SYS_UPTIME:  ret = (int32_t)timer_ticks();                    break;
    case SYS_OPEN:    ret = sys_open(r->ebx, r->ecx);                  break;
    case SYS_READ:    ret = sys_read(r->ebx, r->ecx, r->edx);          break;
    case SYS_CLOSE:   ret = sys_close(r->ebx);                         break;
    case SYS_READDIR: ret = sys_readdir(r->ebx, r->ecx, r->edx);       break;
    case SYS_MKDIR:   ret = sys_path_op(r->ebx, fat_mkdir);            break;
    case SYS_UNLINK:  ret = sys_path_op(r->ebx, fat_delete);           break;
    case SYS_CHDIR:   ret = sys_chdir(r->ebx);                         break;
    case SYS_GETCWD:  ret = sys_getcwd(r->ebx, r->ecx);                break;
    case SYS_STAT:    ret = sys_stat(r->ebx, r->ecx);                  break;
    case SYS_SEEK:    ret = sys_seek(r->ebx, r->ecx);                  break;
    case SYS_SPAWN:   ret = sys_spawn(r->ebx, r->ecx, r->edx);         break;
    case SYS_WAIT:    ret = sys_wait(r->ebx);                          break;
    case SYS_SBRK:    ret = process_sbrk((int32_t)r->ebx);             break;
    case SYS_MEMINFO: ret = process_memory_kb(task_current()->id);     break;
    case SYS_RESOLVE: ret = sys_resolve(r->ebx, r->ecx);               break;
    case SYS_CONNECT: ret = sys_connect(r->ebx, r->ecx);               break;
    case SYS_SEND:    ret = sys_send(r->ebx, r->ecx, r->edx);          break;
    case SYS_RECV:    ret = sys_recv(r->ebx, r->ecx, r->edx);          break;
    case SYS_SCLOSE:  ret = sys_sclose(r->ebx);                        break;
    case SYS_GFX_OPEN:  ret = ugfx_open((int)r->ebx, (int)r->ecx, (struct gfxinfo *)r->edx); break;
    case SYS_GFX_CLOSE: ret = ugfx_close();                            break;
    case SYS_MOUSE:   ret = sys_mouse(r->ebx);                         break;
    case SYS_GETKEY:  ret = sys_getkey();                              break;
    default:          ret = ENOSYS;
    }
    r->eax = (uint32_t)ret;              /* popa in isr_common puts it back in EAX */
}
