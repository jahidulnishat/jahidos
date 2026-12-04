/* files.c - a user program that uses the file system calls:
 * mkdir, open/write/close, open/read, append, readdir, unlink, chdir. */
#include "user/ulib.h"

static int check(int32_t r, const char *what) {
    if (r >= 0) return 1;
    print("  "); print(what); print(" failed: "); print(strerror(r)); print("\n");
    return 0;
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    char cwd[128];
    sys_getcwd(cwd, sizeof cwd);
    print("files: started in "); print(cwd); print("\n");

    int32_t r = sys_mkdir("/notes");
    if (r != EEXIST && !check(r, "mkdir /notes")) return 1;
    if (!check(sys_chdir("/notes"), "chdir")) return 1;

    /* write a file with a long name (relative to the new cwd) */
    const char *name = "Hello from ring 3.txt";
    int fd = sys_open(name, O_WRITE | O_CREATE | O_TRUNC);
    if (!check(fd, "open for writing")) return 1;
    const char *text = "This file was written by a user program\nthrough open/write/close.\n";
    sys_write(fd, text, strlen(text));
    check(sys_close(fd), "close");

    fd = sys_open(name, O_WRITE | O_APPEND);
    if (!check(fd, "open for append")) return 1;
    sys_write(fd, "(this line was appended)\n", 25);
    sys_close(fd);

    /* read it back */
    char buf[256];
    fd = sys_open(name, O_READ);
    if (!check(fd, "open for reading")) return 1;
    int32_t n = sys_read(fd, buf, sizeof buf - 1);
    sys_close(fd);
    if (!check(n, "read")) return 1;
    buf[n] = '\0';
    print("read back "); print_num(n); print(" bytes:\n"); print(buf);

    /* errors come back as numbers, never crash the kernel */
    print("open of a missing file: "); print(strerror(sys_open("nope.txt", O_READ))); print("\n");
    print("read from a bad fd:     "); print(strerror(sys_read(42, buf, 1))); print("\n");
    fd = sys_open(name, O_READ);
    print("read into kernel memory: "); print(strerror(sys_read(fd, (void *)0xC0100000, 16))); print("\n");
    print("read over my own code:   "); print(strerror(sys_read(fd, (void *)main, 16))); print("\n");
    sys_close(fd);

    /* list the directory */
    sys_getcwd(cwd, sizeof cwd);
    print("contents of "); print(cwd); print(":\n");
    struct dirinfo d;
    for (uint32_t i = 0; sys_readdir(".", i, &d) == 1; i++) {
        print("  "); print(d.name); print(d.is_dir ? "/" : ""); print("  ");
        print_num((int32_t)d.size); print(" bytes\n");
    }
    return 0;
}
