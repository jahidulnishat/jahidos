/* fstest.c - a stress test for the filesystem: makes a directory, fills it
 * with 100 files with long names (so the directory must grow past its
 * first cluster), checks every file, then deletes everything again. */
#include "user/ulib.h"

#define FILES 100

static void make_name(char *out, int i) {        /* "test file number 042.txt" */
    const char *base = "test file number ";
    int n = 0;
    while (base[n]) { out[n] = base[n]; n++; }
    out[n++] = (char)('0' + i / 100);
    out[n++] = (char)('0' + i / 10 % 10);
    out[n++] = (char)('0' + i % 10);
    memcpy(out + n, ".txt", 5);
}

static int fail(const char *what, int32_t err) {
    print("FAIL: "); print(what); print(": "); print(strerror(err)); print("\n");
    return 1;
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    char name[40];
    int32_t r = sys_mkdir("/fstest");
    if (r < 0) return fail("mkdir /fstest", r);
    if ((r = sys_chdir("/fstest")) < 0) return fail("chdir", r);

    print("writing "); print_num(FILES); print(" files with long names...\n");
    for (int i = 0; i < FILES; i++) {
        make_name(name, i);
        int fd = sys_open(name, O_WRITE | O_CREATE);
        if (fd < 0) return fail(name, fd);
        sys_write(fd, name, strlen(name));        /* each file holds its own name */
        if ((r = sys_close(fd)) < 0) return fail(name, r);
    }

    int count = 0;
    struct dirinfo d;
    while (sys_readdir(".", (uint32_t)count, &d) == 1) count++;
    print("readdir sees "); print_num(count); print(" entries\n");
    if (count != FILES) return fail("readdir count", EIO);

    print("reading every file back...\n");
    for (int i = 0; i < FILES; i++) {
        char buf[40];
        make_name(name, i);
        int fd = sys_open(name, O_READ);
        if (fd < 0) return fail(name, fd);
        int32_t n = sys_read(fd, buf, sizeof buf - 1);
        sys_close(fd);
        buf[n < 0 ? 0 : n] = '\0';
        if (strcmp(buf, name) != 0) return fail("content check", EIO);
    }

    print("deleting them...\n");
    for (int i = 0; i < FILES; i++) {
        make_name(name, i);
        if ((r = sys_unlink(name)) < 0) return fail(name, r);
    }
    sys_chdir("/");
    if ((r = sys_unlink("/fstest")) < 0) return fail("rmdir /fstest", r);
    print("fstest: all passed\n");
    return 0;
}
