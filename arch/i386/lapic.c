/* lapic.c - local APIC registers and inter-processor interrupts (IPIs).
 *
 * Each CPU has a local APIC at the same physical address (normally
 * 0xFEE00000); each CPU sees its OWN one there. Registers are 32 bits,
 * 16 bytes apart. The ones we use:
 *   0x020 ID        bits 24-31 = this CPU's APIC id
 *   0x0B0 EOI       write 0 when an interrupt from the APIC is handled
 *   0x0F0 SPURIOUS  bit 8 = APIC on, bits 0-7 = vector for spurious interrupts
 *   0x280 ERROR STATUS
 *   0x350 / 0x360   LINT0 / LINT1: how the two interrupt pins are delivered
 *   0x300 / 0x310   interrupt command register (ICR) low / high:
 *                   high bits 24-31 = target APIC id, writing low SENDS it;
 *                   low bit 12 = still being delivered
 * Starting another CPU (Intel's "universal startup algorithm"):
 *   INIT IPI, wait 10 ms, STARTUP IPI (vector = page number of the start
 *   code, which runs in 16-bit real mode), and once more if it did not start.
 * The legacy PIC keeps sending the timer, keyboard ... to CPU 0 only.
 */
#include "arch/lapic.h"
#include "arch/paging.h"

#define REG_ID       0x020
#define REG_EOI      0x0B0
#define REG_SPURIOUS 0x0F0
#define REG_ESR      0x280
#define REG_LINT0    0x350
#define REG_LINT1    0x360
#define REG_ICR_LOW  0x300
#define REG_ICR_HIGH 0x310

#define ICR_INIT     0x00000500
#define ICR_STARTUP  0x00000600
#define ICR_ASSERT   0x00004000
#define ICR_BUSY     0x00001000

static volatile uint32_t *lapic;
volatile uint32_t *lapic_eoi_register;

static uint32_t rd(uint32_t reg)             { return lapic[reg / 4]; }
static void     wr(uint32_t reg, uint32_t v) { lapic[reg / 4] = v; (void)lapic[REG_ID / 4]; }   /* read: wait for the write */

int lapic_init(uint32_t phys) {
    if (!lapic) lapic = paging_map_mmio(phys, 4096);
    if (!lapic) return 0;
    lapic_eoi_register = lapic + REG_EOI / 4;
    lapic_enable();
    wr(REG_LINT0, 0x700);           /* CPU 0: the old PIC's interrupts come in here (ExtINT) */
    wr(REG_LINT1, 0x400);           /* ... and NMI */
    return 1;
}

void lapic_enable(void) {
    wr(REG_SPURIOUS, 0x100 | SPURIOUS_VECTOR);
    wr(REG_ESR, 0);
}

uint8_t lapic_id(void) { return (uint8_t)(rd(REG_ID) >> 24); }

static void send(uint8_t apic_id, uint32_t low) {
    wr(REG_ESR, 0);
    wr(REG_ICR_HIGH, (uint32_t)apic_id << 24);
    wr(REG_ICR_LOW, low);
    for (int i = 0; i < 1000000 && (rd(REG_ICR_LOW) & ICR_BUSY); i++) __asm__ volatile ("pause");
}

void lapic_send_init(uint8_t apic_id)                    { send(apic_id, ICR_INIT | ICR_ASSERT); }
void lapic_send_startup(uint8_t apic_id, uint32_t page)  { send(apic_id, ICR_STARTUP | (page >> 12)); }
void lapic_send_ipi(uint8_t apic_id, uint8_t vector)     { send(apic_id, ICR_ASSERT | vector); }
