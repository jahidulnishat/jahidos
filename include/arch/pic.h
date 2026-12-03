/* pic.h - the two 8259 Programmable Interrupt Controllers */
#ifndef ARCH_PIC_H
#define ARCH_PIC_H
#include <stdint.h>

#define PIC_IRQ_BASE 32                /* IRQ n arrives as interrupt 32+n */

void     pic_remap(void);              /* IRQ 0-15 -> interrupts 32-47 */
void     pic_send_eoi(int irq);        /* "End Of Interrupt": ready for the next one */
uint16_t pic_get_isr(void);            /* which IRQs are being served right now */

#endif
