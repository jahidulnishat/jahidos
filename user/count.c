/* count.c - counts to 10, sleeping between numbers (SYS_SLEEP).
 * While it sleeps, other tasks get the CPU. Press Esc to stop it. */
#include "user/ulib.h"

void count_main(void) {
    print("Counting to 10 (press Esc to stop me):");
    for (int i = 1; i <= 10; i++) {
        print(" ");
        print_num(i);
        sys_sleep(300);
    }
    print("\nDone!\n");
    sys_exit(10);
}
