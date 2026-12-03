/* pic.c - the 8259 PIC (Programmable Interrupt Controller).
 *
 * The PC has two PICs: master (IRQ 0-7) and slave (IRQ 8-15), the slave
 * is chained into the master's IRQ 2. By default the master delivers
 * IRQ 0-7 as interrupts 8-15, which CLASH with CPU exceptions
 * (8 = double fault!). So we "remap" them to 32-47.
 */
#include "arch/pic.h"
#include "arch/io.h"

#define PIC1_CMD  0x20
#define PIC1_DATA 0x21
#define PIC2_CMD  0xA0
#define PIC2_DATA 0xA1
#define PIC_EOI   0x20
#define PIC_READ_ISR 0x0B

/* Tiny delay: write to an unused port so old PICs can keep up */
static inline void io_wait(void) { outb(0x80, 0); }

void pic_remap(void) {
    outb(PIC1_CMD, 0x11);  io_wait();      /* ICW1: start init, ICW4 follows */
    outb(PIC2_CMD, 0x11);  io_wait();
    outb(PIC1_DATA, PIC_IRQ_BASE);     io_wait();   /* ICW2: master -> 32-39 */
    outb(PIC2_DATA, PIC_IRQ_BASE + 8); io_wait();   /*       slave  -> 40-47 */
    outb(PIC1_DATA, 4);    io_wait();      /* ICW3: slave sits on IRQ 2      */
    outb(PIC2_DATA, 2);    io_wait();      /*       slave's cascade id is 2  */
    outb(PIC1_DATA, 0x01); io_wait();      /* ICW4: 8086 mode                */
    outb(PIC2_DATA, 0x01); io_wait();
    outb(PIC1_DATA, 0x00);                 /* unmask (enable) all IRQ lines  */
    outb(PIC2_DATA, 0x00);
}

void pic_send_eoi(int irq) {
    if (irq >= 8) outb(PIC2_CMD, PIC_EOI); /* slave too, if it was involved */
    outb(PIC1_CMD, PIC_EOI);
}

uint16_t pic_get_isr(void) {
    outb(PIC1_CMD, PIC_READ_ISR);
    outb(PIC2_CMD, PIC_READ_ISR);
    return (uint16_t)(inb(PIC2_CMD) << 8 | inb(PIC1_CMD));
}
