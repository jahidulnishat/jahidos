/* vmtest.c - demand paging: memory is only real once it is touched.
 *   vmtest            heap and stack growth, step by step
 *   vmtest overflow   recurse forever: the stack hits its 1 MB limit */
#include "user/ulib.h"

static void show(const char *what) {
    print_padded(what, 44);
    print_num_padded(sys_meminfo(), 5);
    print(" KB mapped\n");
}

/* Uses ~1 KB of stack per call */
static uint32_t dive(int depth) {
    volatile uint8_t buffer[1000];
    buffer[0] = (uint8_t)depth;
    if (depth == 0) return buffer[0];
    return dive(depth - 1) + buffer[0];
}

static uint32_t forever(uint32_t n) {
    volatile uint8_t buffer[4000];
    buffer[0] = (uint8_t)n;
    if (n == 0xFFFFFFFF) return 0;                /* never: the stack runs out long before */
    return forever(n + 1) + buffer[0];
}

int main(int argc, char **argv) {
    if (argc > 1 && strcmp(argv[1], "overflow") == 0) {
        print("Recursing until the 1 MB stack is used up...\n");
        return (int)forever(0);
    }
    show("at start (code, data, one stack page):");

    uint8_t *big = malloc(2 * 1024 * 1024);
    print("malloc(2 MB) returned "); print_hex((uint32_t)big); print("\n");
    show("after malloc, before touching it:");

    for (uint32_t i = 0; i < 1024 * 1024; i += 4096) big[i] = 1;   /* the first 1 MB */
    show("after writing to the first 1 MB:");

    dive(200);
    show("after a 200 KB deep recursion (stack grew):");

    free(big);
    uint8_t *again = malloc(1024 * 1024);
    print("free + malloc(1 MB) reuses the same memory: ");
    print(again == big ? "yes\n" : "NO\n");

    int ok = 1;
    for (int i = 0; i < 100; i++) {               /* many small blocks */
        char *s = malloc(100);
        if (!s) { ok = 0; break; }
        memset(s, 'x', 100);
        if (i % 2) free(s);
    }
    print(ok ? "100 small mallocs: ok\n" : "small mallocs FAILED\n");
    return ok ? 0 : 1;
}
