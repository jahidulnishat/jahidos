/* syscall.h - system call numbers (shared by the kernel and user/ulib.c)
 *
 * A user program puts the number in EAX and the arguments in EBX, ECX,
 * EDX, then executes `int 0x80`. The result comes back in EAX: a value
 * >= 0 means success, a negative value is one of the E* errors below.
 */
#ifndef KERNEL_SYSCALL_H
#define KERNEL_SYSCALL_H
#include <stdint.h>

#define SYS_EXIT     0    /* exit(code)                          never returns   */
#define SYS_WRITE    1    /* write(fd, buffer, length)           bytes written   */
#define SYS_SLEEP    2    /* sleep(milliseconds)                 0               */
#define SYS_GETPID   3    /* getpid()                            task id         */
#define SYS_UPTIME   4    /* uptime()                            timer ticks     */
#define SYS_OPEN     5    /* open(path, O_* flags)               fd              */
#define SYS_READ     6    /* read(fd, buffer, length)            bytes, 0 = end  */
#define SYS_CLOSE    7    /* close(fd)                           0 (saves file)  */
#define SYS_READDIR  8    /* readdir(dir path, index, &dirinfo)  1 = got one, 0 = end */
#define SYS_MKDIR    9    /* mkdir(path)                         0               */
#define SYS_UNLINK  10    /* unlink(path): file or empty dir     0               */
#define SYS_CHDIR   11    /* chdir(path)                         0               */
#define SYS_GETCWD  12    /* getcwd(buffer, size)                length          */
#define SYS_STAT    13    /* stat(path, &dirinfo)                0               */
#define SYS_SEEK    14    /* seek(fd, position)                  new position    */
#define SYS_SPAWN   15    /* spawn(program, args, flags)         pid (task id)   */
#define SYS_WAIT    16    /* wait(pid): a foreground child       its exit code   */
#define SYS_SBRK    17    /* sbrk(increment): grow/shrink heap   old heap end    */
#define SYS_MEMINFO 18    /* meminfo()                           KB mapped for me */
#define SYS_RESOLVE 19    /* resolve(name, &ip): DNS lookup      0 (ip in host order) */
#define SYS_CONNECT 20    /* connect(ip, port): TCP              socket number    */
#define SYS_SEND    21    /* send(socket, buffer, length)        bytes sent       */
#define SYS_RECV    22    /* recv(socket, buffer, length)        bytes, 0 = closed by the other side */
#define SYS_SCLOSE  23    /* sclose(socket)                      0               */
#define SYS_GFX_OPEN  24  /* gfx_open(width, height, &gfxinfo): graphics mode, screen mapped for me */
#define SYS_GFX_CLOSE 25  /* gfx_close(): back to the text screen   0           */
#define SYS_MOUSE   26    /* mouse(&mouseinfo): pointer + buttons, never waits    */
#define SYS_GETKEY  27    /* getkey(): a key if one is waiting, else 0 (never waits) */
#define SYS_COUNT   28

#define MAX_SOCKETS 4     /* open TCP connections per process */

/* spawn() flags */
#define SPAWN_BACKGROUND 1   /* do not wait for it (like `prog &`); wait() is not allowed */

/* What gfx_open() fills in. Pixels are 0x00RRGGBB; pixel (x, y) is at
 * pixels + y * pitch + x * 4. The memory is the real screen. */
struct gfxinfo {
    uint32_t width, height, pitch;
    uint32_t pixels;          /* address of pixel (0, 0) in the program's memory */
    uint8_t  font[256 * 16];  /* the 8x16 VGA font: 16 rows of 8 bits per character */
};

/* What mouse() fills in */
struct mouseinfo {
    int32_t x, y;             /* pointer position, inside the graphics screen */
    int32_t buttons;          /* bit 0 left, bit 1 right, bit 2 middle */
};
#define BUTTON_LEFT   1
#define BUTTON_RIGHT  2
#define BUTTON_MIDDLE 4

/* Exit codes the kernel chooses */
#define EXIT_CRASHED (-1)    /* killed by a CPU exception */
#define EXIT_KILLED  (-2)    /* stopped with Ctrl+C or kill */

/* Standard file descriptors; files get 3 and up */
#define STDIN   0
#define STDOUT  1
#define STDERR  2
#define MAX_FILES 8       /* open files per process */

/* open() flags */
#define O_READ    1
#define O_WRITE   2
#define O_CREATE  4       /* create the file if it does not exist */
#define O_TRUNC   8       /* start with an empty file */
#define O_APPEND 16       /* every write goes to the end */

/* What readdir() and stat() fill in */
struct dirinfo {
    char     name[64];
    uint32_t size;
    int32_t  is_dir;
};

#define EFAULT      (-1)  /* bad pointer: memory the program may not touch */
#define ENOSYS      (-2)  /* no such system call */
#define EBADF       (-3)  /* not an open file descriptor (or wrong mode) */
#define EMFILE      (-4)  /* too many open files */
#define EINVAL      (-5)  /* bad argument */
#define ENOMEM      (-6)
#define ENOENT      (-7)  /* no such file or directory */
#define EEXIST      (-8)
#define ENOTDIR     (-9)
#define EISDIR      (-10)
#define ENOTEMPTY   (-11)
#define ENOSPC      (-12) /* disk or directory full */
#define EIO         (-13)
#define EFBIG       (-14) /* file too big */
#define ENAME       (-15) /* bad name or path too long */
#define ENOEXEC     (-16) /* not a valid program (ELF) */
#define EBUSY       (-17) /* busy: no free process slot, screen in use */
#define ENETUNREACH (-18) /* no network / no route */
#define ECONNREFUSED (-19)
#define ETIMEDOUT   (-20)
#define EINTR       (-21) /* interrupted (Ctrl+C) */
#define ENOTCONN    (-22)
#define ENODEV      (-23) /* no such device (e.g. no graphics card) */

#ifndef USER_CODE
#include "arch/idt.h"
void syscall_handler(struct registers *r);   /* called from isr.c for int 0x80 */
#endif

#endif
