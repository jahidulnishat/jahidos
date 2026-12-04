/* busy.c - burns CPU in ring 3 for 3 seconds without any system call
 * in its inner loop. Only the timer interrupt (arriving while the CPU is
 * in USER mode, using the kernel stack from the TSS) lets others run. */
#include "user/ulib.h"

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    print("Busy in ring 3 for 3 seconds (one dot = 2 million loops): ");
    uint32_t end = sys_uptime() + 300, loops = 0;
    while (sys_uptime() < end) {
        for (volatile int i = 0; i < 2000000; i++) { }    /* pure user-mode work */
        print(".");
        loops++;
    }
    print("\nDone: "); print_num((int32_t)loops * 2); print(" million loops.\n");
    return 0;
}
