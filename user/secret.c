/* secret.c - shows that every process has its own private memory.
 * `my_secret` is an ordinary global variable, so every copy of this
 * program has it at the SAME virtual address. Each copy writes its own
 * value, sleeps, and checks nobody changed it. Run several at once:
 *     run secret &      run secret &      run secret
 * If processes shared memory, they would overwrite each other. */
#include "user/ulib.h"

static volatile uint32_t my_secret;        /* in .bss: starts as 0 */

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    int32_t pid = sys_getpid();
    uint32_t mine = 1000 * (uint32_t)pid + 7;

    print("[secret "); print_num(pid); print("] my_secret at address ");
    print_hex((uint32_t)&my_secret); print(" starts as ");
    print_num((int32_t)my_secret); print(", writing "); print_num((int32_t)mine); print("\n");

    for (int round = 0; round < 6; round++) {
        my_secret = mine;
        sys_sleep(250);                       /* the others run and write too */
        if (my_secret != mine) {
            print("[secret "); print_num(pid); print("] MY MEMORY WAS CHANGED!\n");
            return 1;
        }
    }
    print("[secret "); print_num(pid); print("] still "); print_num((int32_t)my_secret);
    print(": nobody touched my memory\n");
    return 0;
}
