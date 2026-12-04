/* echo.c - print the arguments: echo hello world
 * echo <text> > <file> writes the text into a file instead. */
#include "user/ulib.h"

int main(int argc, char **argv) {
    int out = STDOUT, last = argc;
    if (argc >= 3 && strcmp(argv[argc - 2], ">") == 0) {     /* echo text > file */
        out = sys_open(argv[argc - 1], O_WRITE | O_CREATE | O_TRUNC);
        if (out < 0) { print("echo: "); print(argv[argc - 1]); print(": "); print(strerror(out)); print("\n"); return 1; }
        last = argc - 2;
    }
    for (int i = 1; i < last; i++) {
        if (i > 1) sys_write(out, " ", 1);
        sys_write(out, argv[i], strlen(argv[i]));
    }
    sys_write(out, "\n", 1);
    if (out != STDOUT) return sys_close(out) < 0;
    return 0;
}
