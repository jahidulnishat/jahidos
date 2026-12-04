/* smp.h - start the other CPUs and give them work */
#ifndef ARCH_SMP_H
#define ARCH_SMP_H
#include <stdint.h>
#include "arch/acpi.h"     /* MAX_CPUS */

struct cpu {
    uint8_t apic_id;
    volatile int online;            /* the CPU is running ap_main (CPU 0: always) */
    volatile uint32_t jobs;         /* jobs it has finished */
    /* its mailbox: smp_run puts a job here and wakes it with an IPI */
    void (*volatile fn)(void *);
    void *volatile arg;
    volatile int busy;              /* 1 = a job is waiting or running */
};

void smp_init(void);                /* find the CPUs (ACPI) and start them */
int  smp_cpus(void);                /* CPUs found (online or not) */
int  smp_online(void);              /* CPUs running, CPU 0 included */
const struct cpu *smp_cpu(int i);   /* 0 = the boot CPU */
const char *smp_status(void);       /* how the start went, for `smp` */

/* Run fn(arg) on CPU i (1 ..), with interrupts off. 0 = started,
 * -1 = no such CPU or it is still busy. It must not use the scheduler,
 * locks, the heap or the screen: CPU 0 owns all of those. */
int  smp_run(int i, void (*fn)(void *), void *arg);
int  smp_busy(int i);               /* its job is not finished yet */

#endif
