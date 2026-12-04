/* evil.c - a "bad" program that tries to break out of user mode.
 * The kernel must stop it every time - and survive. */
#include "user/ulib.h"

#define KERNEL_ADDRESS 0xC0100000      /* where the kernel's code starts (higher half) */

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    print("Evil program: I will steal kernel memory!\n");

    print("  1) Asking the kernel to print kernel memory for me... ");
    int32_t r = sys_write(STDOUT, (const char *)KERNEL_ADDRESS, 16);
    print(r < 0 ? "REFUSED (bad pointer)\n" : "it worked?!\n");

    print("  2) Reading kernel memory directly...\n");
    volatile uint32_t secret = *(volatile uint32_t *)KERNEL_ADDRESS;   /* page fault! */
    print("  ...got it: "); print_num((int32_t)secret); print("  (this must never appear)\n");
    return 0;
}
