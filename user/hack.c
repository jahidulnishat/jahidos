/* hack.c - tries privileged instructions that only ring 0 may use.
 * `cli` would switch off ALL interrupts (and the scheduler with them).
 * In ring 3 the CPU refuses with a General Protection Fault. */
#include "user/ulib.h"

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    print("Hack program: turning off interrupts with 'cli' to freeze the OS...\n");
    __asm__ volatile ("cli");
    print("  ...interrupts are off, I own the machine!  (this must never appear)\n");
    return 0;
}
