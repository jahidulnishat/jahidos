/* lapic.h - the local APIC: every CPU's own interrupt controller */
#ifndef ARCH_LAPIC_H
#define ARCH_LAPIC_H
#include <stdint.h>

#define IPI_WAKE_VECTOR 0xF0         /* "there is work for you" */
#define SPURIOUS_VECTOR 0xFF

int      lapic_init(uint32_t phys);  /* map the registers; turn on this CPU's APIC; 1 = ok */
void     lapic_enable(void);         /* turn on the calling CPU's APIC (each CPU does it) */
uint8_t  lapic_id(void);             /* the calling CPU's APIC id */
void     lapic_send_init(uint8_t apic_id);
void     lapic_send_startup(uint8_t apic_id, uint32_t page);   /* start running at page (< 1 MB) */
void     lapic_send_ipi(uint8_t apic_id, uint8_t vector);
extern volatile uint32_t *lapic_eoi_register;   /* written by the IPI stub in ap_boot.asm */

#endif
