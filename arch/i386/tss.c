/* tss.c - the Task State Segment.
 *
 * We don't use the TSS for hardware task switching (nobody does). We need
 * it for one thing only: when an interrupt or system call arrives while
 * the CPU runs USER code (ring 3), the CPU must switch to a KERNEL stack
 * before saving anything. It takes that stack from tss.ss0 : tss.esp0.
 * Every task has its own kernel stack, so the scheduler updates esp0
 * on each task switch.
 */
#include "arch/tss.h"
#include "arch/gdt.h"
#include "lib/string.h"

struct tss {
    uint32_t prev, esp0, ss0, esp1, ss1, esp2, ss2;
    uint32_t cr3, eip, eflags, eax, ecx, edx, ebx, esp, ebp, esi, edi;
    uint32_t es, cs, ss, ds, fs, gs, ldt;
    uint16_t trap, iomap_base;
} __attribute__((packed));

static struct tss tss;

void tss_init(void) {
    memset(&tss, 0, sizeof tss);
    tss.ss0 = KERNEL_DATA_SEG;
    tss.iomap_base = sizeof tss;          /* no I/O permission map: ring 3 gets no ports */
    gdt_set_tss((uint32_t)&tss, sizeof tss - 1);
    __asm__ volatile ("ltr %w0" : : "r"(TSS_SEG));   /* load the task register */
}

void tss_set_kernel_stack(uint32_t esp0) { tss.esp0 = esp0; }
