/* irq.c - route hardware interrupts to the driver that wants them.
 *
 * A driver calls irq_install_handler(n, fn). When IRQ n fires, the stub
 * in irq_stubs.asm saves the registers and calls irq_handler(), which
 * tells the PIC "done" (EOI) and then calls fn. Without the EOI the PIC
 * would never send that IRQ again.
 *
 * The EOI goes out BEFORE fn on purpose: the timer handler may switch to
 * another task and only come back much later. Interrupts stay off until
 * the `iret` anyway, so the handler cannot be interrupted by itself.
 */
#include "arch/irq.h"
#include "kernel/process.h"
#include "arch/pic.h"
#include "arch/gdt.h"

extern uint32_t irq_stub_table[16];   /* addresses of irq0..irq15 (irq_stubs.asm) */
static irq_handler_t handlers[16];

void irq_init(void) {
    pic_remap();
    for (int i = 0; i < 16; i++)       /* 0x8E = present, ring 0, interrupt gate */
        idt_set_gate(PIC_IRQ_BASE + i, irq_stub_table[i], KERNEL_CODE_SEG, 0x8E);
}

void irq_install_handler(int irq, irq_handler_t h) { if (irq >= 0 && irq < 16) handlers[irq] = h; }
void irq_uninstall_handler(int irq)                { if (irq >= 0 && irq < 16) handlers[irq] = 0; }

void irq_handler(struct registers *r) {
    int irq = (int)r->int_no - PIC_IRQ_BASE;

    /* IRQ 7 and 15 can be "spurious" (noise on the line). If the PIC says
     * it is not really in service, ignore it and send NO EOI to that PIC.
     * A spurious IRQ 15 still needs an EOI for the master (cascade line). */
    if ((irq == 7 || irq == 15) && !(pic_get_isr() & (1 << irq))) {
        if (irq == 15) pic_send_eoi(0);
        return;
    }

    pic_send_eoi(irq);
    if (handlers[irq]) handlers[irq](r);
    if ((r->cs & 3) == 3) process_check_kill(r);   /* a killed process dies here */
}
