/* smp.c - symmetric multiprocessing: wake up the other CPUs.
 *
 * At power-on only one CPU runs (the "bootstrap processor", CPU 0); the
 * others wait for a STARTUP IPI. We find them in the ACPI MADT, copy the
 * trampoline (ap_boot.asm) to physical 0x8000 and start them one by one,
 * each with its own 8 KB stack. A started CPU loads our GDT and IDT,
 * switches on its local APIC and waits for work in ap_main().
 *
 * How far this goes: the scheduler, every task, all interrupts from
 * devices and every lock stay on CPU 0 (our locks are "interrupts off",
 * which only works on one CPU). The other CPUs run plain jobs given to
 * them with smp_run(): pure computation on memory nobody else touches,
 * like the parallel prime count of the `smp` command. Each CPU has a
 * mailbox; the job is published with a memory barrier, then an IPI wakes
 * the CPU from `hlt`.
 */
#include "arch/smp.h"
#include "arch/lapic.h"
#include "arch/gdt.h"
#include "arch/idt.h"
#include "arch/paging.h"
#include "arch/memlayout.h"
#include "drivers/timer.h"
#include "mm/heap.h"
#include "lib/string.h"
#include "lib/kprintf.h"

#define AP_START    0x8000          /* must match ap_boot.asm */
#define STACK_SIZE  8192

extern const uint8_t ap_trampoline[], ap_trampoline_end[];
extern uint32_t ap_tramp_cr3, ap_tramp_entry;           /* inside the blob */
extern uint8_t boot_page_directory[];                   /* boot.asm */
extern void ap_entry(void), ipi_wake_stub(void), spurious_stub(void);

/* read by ap_entry before it has a stack */
uint32_t ap_kernel_cr3;
uint32_t ap_stack_top;

static struct cpu cpus[MAX_CPUS];
static int ncpus = 1;
static const char *status = "not started";

int smp_cpus(void) { return ncpus; }
const struct cpu *smp_cpu(int i) { return (i >= 0 && i < ncpus) ? &cpus[i] : 0; }
const char *smp_status(void) { return status; }

int smp_online(void) {
    int n = 0;
    for (int i = 0; i < ncpus; i++) n += cpus[i].online;
    return n;
}

/* ---- running on an AP ---- */

void ap_main(void) {
    gdt_load();
    idt_load();
    lapic_enable();
    uint8_t id = lapic_id();
    struct cpu *me = 0;
    for (int i = 1; i < ncpus; i++) if (cpus[i].apic_id == id) me = &cpus[i];
    if (!me) for (;;) __asm__ volatile ("cli; hlt");
    __sync_synchronize();
    me->online = 1;

    for (;;) {
        __asm__ volatile ("cli");
        if (me->busy) {
            me->fn(me->arg);
            __sync_synchronize();        /* results are visible before "done" */
            me->jobs++;
            me->busy = 0;
        } else {
            /* sti takes effect after the NEXT instruction, so an IPI that
             * arrives in between still wakes us from this hlt */
            __asm__ volatile ("sti; hlt");
        }
    }
}

/* ---- on CPU 0 ---- */

int smp_run(int i, void (*fn)(void *), void *arg) {
    if (i <= 0 || i >= ncpus || !cpus[i].online || cpus[i].busy) return -1;
    cpus[i].fn = fn;
    cpus[i].arg = arg;
    __sync_synchronize();               /* the job is complete before it is "busy" */
    cpus[i].busy = 1;
    lapic_send_ipi(cpus[i].apic_id, IPI_WAKE_VECTOR);
    return 0;
}

int smp_busy(int i) { return i > 0 && i < ncpus && cpus[i].busy; }

static int wait_online(struct cpu *c, uint32_t ms) {
    uint32_t end = timer_ticks() + ms / 10 + 1;
    while (!c->online && timer_ticks() < end) __asm__ volatile ("pause");
    return c->online;
}

void smp_init(void) {
    struct acpi_cpus found;
    if (!acpi_find_cpus(&found)) { status = "no ACPI MADT: one CPU"; return; }
    if (!lapic_init(found.lapic_phys)) { status = "local APIC not mapped"; return; }

    uint8_t bsp = lapic_id();
    cpus[0].apic_id = bsp;
    cpus[0].online = 1;
    ncpus = 1;
    for (int i = 0; i < found.count && ncpus < MAX_CPUS; i++)
        if (found.apic_id[i] != bsp) cpus[ncpus++].apic_id = found.apic_id[i];
    if (ncpus == 1) { status = "only one CPU"; return; }

    idt_set_gate(IPI_WAKE_VECTOR, (uint32_t)ipi_wake_stub, KERNEL_CODE_SEG, 0x8E);
    idt_set_gate(SPURIOUS_VECTOR, (uint32_t)spurious_stub, KERNEL_CODE_SEG, 0x8E);

    /* the trampoline and its data words */
    uint8_t *page = P2V(AP_START);
    uint32_t size = (uint32_t)(ap_trampoline_end - ap_trampoline);
    memcpy(page, ap_trampoline, size);
    *(uint32_t *)(page + ((uint8_t *)&ap_tramp_cr3 - ap_trampoline)) = V2P(boot_page_directory);
    *(uint32_t *)(page + ((uint8_t *)&ap_tramp_entry - ap_trampoline)) = (uint32_t)ap_entry;
    ap_kernel_cr3 = V2P(paging_kernel_directory());

    for (int i = 1; i < ncpus; i++) {
        uint8_t *stack = kmalloc(STACK_SIZE);
        if (!stack) break;
        ap_stack_top = (uint32_t)stack + STACK_SIZE;
        __sync_synchronize();
        lapic_send_init(cpus[i].apic_id);
        timer_sleep_ms(10);
        lapic_send_startup(cpus[i].apic_id, AP_START);
        if (!wait_online(&cpus[i], 20)) {
            lapic_send_startup(cpus[i].apic_id, AP_START);   /* the spec says: try twice */
            wait_online(&cpus[i], 200);
        }
        if (!cpus[i].online) { kfree(stack); klog("smp: CPU with APIC id %d did not start\n", cpus[i].apic_id); }
    }
    status = smp_online() == ncpus ? "all CPUs started" : "some CPUs did not start";
}
