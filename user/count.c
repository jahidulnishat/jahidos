/* count.c - counts to 10, sleeping between numbers (SYS_SLEEP).
 * While it sleeps, other tasks get the CPU. Press Ctrl+C to stop it. */
#include "user/ulib.h"

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    print("Counting to 10 (press Ctrl+C to stop me):");
    for (int i = 1; i <= 10; i++) {
        print(" ");
        print_num(i);
        sys_sleep(300);
    }
    print("\nDone!\n");
    return 10;
}
