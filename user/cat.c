/* cat.c - print files: cat <file>... */
#include "user/ulib.h"

int main(int argc, char **argv) {
    if (argc < 2) { print("Usage: cat <file>...\n"); return 1; }
    int status = 0;
    for (int i = 1; i < argc; i++) {
        int fd = sys_open(argv[i], O_READ);
        if (fd < 0) { print("cat: "); print(argv[i]); print(": "); print(strerror(fd)); print("\n"); status = 1; continue; }
        char buf[512];
        int32_t n;
        while ((n = sys_read(fd, buf, sizeof buf)) > 0) sys_write(STDOUT, buf, (uint32_t)n);
        sys_close(fd);
    }
    return status;
}
