/* ls.c - list a directory: ls [dir] */
#include "user/ulib.h"

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : ".";
    struct dirinfo d;
    int32_t r = sys_stat(dir, &d);
    if (r < 0) { print("ls: "); print(dir); print(": "); print(strerror(r)); print("\n"); return 1; }
    if (!d.is_dir) { print_num_padded((int32_t)d.size, 9); print("  "); print(d.name); print("\n"); return 0; }

    uint32_t files = 0, dirs = 0, bytes = 0, i = 0;
    while ((r = sys_readdir(dir, i++, &d)) == 1) {
        if (d.is_dir) { print("    <DIR>  "); dirs++; }
        else { print_num_padded((int32_t)d.size, 9); print("  "); files++; bytes += d.size; }
        print(d.name); print(d.is_dir ? "/\n" : "\n");
    }
    if (r < 0) { print("ls: "); print(strerror(r)); print("\n"); return 1; }
    print_num((int32_t)files); print(" files, "); print_num((int32_t)dirs); print(" dirs, ");
    print_num((int32_t)bytes); print(" bytes\n");
    return 0;
}
