/* secret.c - shows that every process has its own private memory.
 * Each copy writes its own secret to the SAME virtual address
 * (0x40000000), sleeps, and checks nobody changed it. Run several at
 * once:  run secret &   run secret &   run secret
 * If processes shared memory, they would overwrite each other. */
#include "user/ulib.h"

#define PRIVATE ((volatile uint32_t *)0x40000000)

void secret_main(void) {
    int32_t pid = sys_getpid();
    uint32_t mine = 1000 * (uint32_t)pid + 7;

    print("[secret "); print_num(pid); print("] address 0x40000000 starts as ");
    print_num((int32_t)*PRIVATE); print(", writing "); print_num((int32_t)mine); print("\n");

    for (int round = 0; round < 6; round++) {
        *PRIVATE = mine;
        sys_sleep(250);                       /* the others run and write too */
        if (*PRIVATE != mine) {
            print("[secret "); print_num(pid); print("] MY MEMORY WAS CHANGED!\n");
            sys_exit(1);
        }
    }
    print("[secret "); print_num(pid); print("] still "); print_num((int32_t)*PRIVATE);
    print(": nobody touched my memory\n");
}
