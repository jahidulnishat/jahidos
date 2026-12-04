/* mkdir.c - make directories: mkdir <dir>... */
#include "user/ulib.h"

int main(int argc, char **argv) {
    if (argc < 2) { print("Usage: mkdir <dir>...\n"); return 1; }
    int status = 0;
    for (int i = 1; i < argc; i++) {
        int32_t r = sys_mkdir(argv[i]);
        if (r < 0) { print("mkdir: "); print(argv[i]); print(": "); print(strerror(r)); print("\n"); status = 1; }
    }
    return status;
}
