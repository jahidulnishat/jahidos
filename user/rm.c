/* rm.c - delete files or empty directories: rm <path>... */
#include "user/ulib.h"

int main(int argc, char **argv) {
    if (argc < 2) { print("Usage: rm <file or empty dir>...\n"); return 1; }
    int status = 0;
    for (int i = 1; i < argc; i++) {
        int32_t r = sys_unlink(argv[i]);
        if (r < 0) { print("rm: "); print(argv[i]); print(": "); print(strerror(r)); print("\n"); status = 1; }
    }
    return status;
}
