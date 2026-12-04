/* hello.c - the first user program: proves it really runs in ring 3 */
#include "user/ulib.h"

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    print("Hello from user mode!\n");
    print("  My process ID (PID):        "); print_num(sys_getpid()); print("\n");
    print("  My privilege level (CPL):   "); print_num(get_cpl());
    print(get_cpl() == 3 ? "  (ring 3 = user mode)\n" : "  (?!)\n");
    uint32_t t = sys_uptime();
    print("  System uptime:              "); print_num(t / 100); print(".");
    print_num(t % 100 / 10); print(" s\n");
    print("Everything I print goes through the SYS_WRITE system call.\n");
    return 0;
}
