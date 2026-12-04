/* smpdemo.c - `smp [limit]`: show the CPUs, then count the primes below
 * `limit` first on one CPU and then on all of them, and compare the time.
 *
 * The work is split into blocks of 1000 numbers dealt out in turn: with
 * N CPUs, CPU k takes blocks k, k+N, k+2N ... so every CPU gets big and
 * small numbers alike. (Splitting by n % N would give a CPU only even
 * numbers when N is even!) Each job writes only its own result; CPU 0
 * adds them up when all are done.
 */
#include "apps/smpdemo.h"
#include "arch/smp.h"
#include "drivers/vga.h"
#include "drivers/timer.h"
#include "kernel/task.h"
#include "lib/kprintf.h"
#include "lib/string.h"

#define BLOCK 1000

struct job {
    uint32_t limit, part, parts;
    volatile uint32_t primes;
};

static int is_prime(uint32_t n) {
    if (n < 2) return 0;
    if (n % 2 == 0) return n == 2;
    for (uint32_t d = 3; d * d <= n; d += 2)
        if (n % d == 0) return 0;
    return 1;
}

static void count_primes(void *arg) {
    struct job *j = arg;
    uint32_t count = 0;
    for (uint32_t b = j->part * BLOCK; b < j->limit; b += j->parts * BLOCK)
        for (uint32_t n = b; n < b + BLOCK && n < j->limit; n++) count += (uint32_t)is_prime(n);
    j->primes = count;
}

static void show_time(uint32_t ticks) { kprintf("%u.%02u s", ticks / 100, ticks % 100); }

void smpdemo_run(int argc, char **argv) {
    uint32_t limit = argc > 1 ? (uint32_t)atoi(argv[1]) : 2000000;
    if (limit < 100 || limit > 50000000) { kprintf("Usage: smp [limit]  (100 .. 50000000)\n"); return; }

    kprintf("%d CPUs found, %d running (%s)\n", smp_cpus(), smp_online(), smp_status());
    for (int i = 0; i < smp_cpus(); i++) {
        const struct cpu *c = smp_cpu(i);
        kprintf("  CPU %d  APIC id %d  %-7s %s  jobs done: %u\n", i, c->apic_id,
                i == 0 ? "boot" : "AP", c->online ? "online " : "offline", c->jobs);
    }

    /* the same work twice: one CPU, then every running CPU */
    static struct job jobs[MAX_CPUS];
    int use[MAX_CPUS], n = 0;
    for (int i = 0; i < smp_cpus(); i++) if (smp_cpu(i)->online) use[n++] = i;

    kprintf("Counting the primes below %u ...\n", limit);
    struct job one = { limit, 0, 1, 0 };
    uint32_t t0 = timer_ticks();
    count_primes(&one);
    uint32_t t1 = timer_ticks() - t0;
    kprintf("  1 CPU:  %u primes in ", one.primes); show_time(t1); kprintf("\n");
    if (n < 2) { kprintf("  (only one CPU is running: try make run, which starts QEMU with -smp 4)\n"); return; }

    t0 = timer_ticks();
    for (int k = 0; k < n; k++) {
        jobs[k].limit = limit; jobs[k].part = (uint32_t)k; jobs[k].parts = (uint32_t)n; jobs[k].primes = 0;
    }
    for (int k = 1; k < n; k++) smp_run(use[k], count_primes, &jobs[k]);
    count_primes(&jobs[0]);                        /* CPU 0 does its share too */
    for (int k = 1; k < n; k++) while (smp_busy(use[k])) task_yield();
    uint32_t tn = timer_ticks() - t0, total = 0;
    for (int k = 0; k < n; k++) total += jobs[k].primes;

    kprintf("  %d CPUs: %u primes in ", n, total); show_time(tn);
    if (tn == 0) tn = 1;
    kprintf("  -> %u.%u times faster", t1 / tn, t1 * 10 / tn % 10);
    uint8_t old = vga_get_color();
    vga_set_fg(total == one.primes ? LIGHT_GREEN : LIGHT_RED);
    kprintf("  %s\n", total == one.primes ? "(same answer)" : "(DIFFERENT ANSWER!)");
    vga_set_color_raw(old);
}
