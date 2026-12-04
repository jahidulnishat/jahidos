/* pci.c - the PCI bus: which devices are plugged in, and where their memory is.
 *
 * Every PCI device has 256 bytes of "configuration space": vendor and
 * device IDs, its class (disk controller, display, ...) and its Base
 * Address Registers (BARs: where its memory or I/O ports are). We read it
 * through two I/O ports: write the address of a register to 0xCF8, then
 * read its value from 0xCFC.
 */
#include "drivers/pci.h"
#include "arch/io.h"
#include "lib/kprintf.h"

#define PCI_ADDRESS 0xCF8
#define PCI_DATA    0xCFC

uint32_t pci_read(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset) {
    uint32_t addr = 0x80000000u | (uint32_t)bus << 16 | (uint32_t)(slot & 31) << 11 |
                    (uint32_t)(func & 7) << 8 | (offset & 0xFC);
    outl(PCI_ADDRESS, addr);
    return inl(PCI_DATA);
}

void pci_write(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset, uint32_t value) {
    uint32_t addr = 0x80000000u | (uint32_t)bus << 16 | (uint32_t)(slot & 31) << 11 |
                    (uint32_t)(func & 7) << 8 | (offset & 0xFC);
    outl(PCI_ADDRESS, addr);
    outl(PCI_DATA, value);
}

/* Command register (offset 4): bit 1 = respond to memory accesses,
 * bit 2 = bus master (the device may read/write RAM itself: DMA) */
void pci_enable_bus_master(const struct pci_device *d) {
    uint32_t cmd = pci_read(d->bus, d->slot, d->func, 0x04);
    pci_write(d->bus, d->slot, d->func, 0x04, (cmd & 0xFFFF) | 0x06);
}

/* Call fn for every device that answers (vendor 0xFFFF = nobody there) */
static int scan(int (*fn)(const struct pci_device *d, void *ctx), void *ctx) {
    for (int bus = 0; bus < 256; bus++)
        for (int slot = 0; slot < 32; slot++)
            for (int func = 0; func < 8; func++) {
                uint32_t id = pci_read((uint8_t)bus, (uint8_t)slot, (uint8_t)func, 0);
                if ((id & 0xFFFF) == 0xFFFF) { if (func == 0) break; else continue; }
                uint32_t cls = pci_read((uint8_t)bus, (uint8_t)slot, (uint8_t)func, 8);
                struct pci_device d = { (uint8_t)bus, (uint8_t)slot, (uint8_t)func,
                                        (uint16_t)id, (uint16_t)(id >> 16),
                                        (uint8_t)(cls >> 24), (uint8_t)(cls >> 16) };
                if (fn(&d, ctx)) return 1;
                /* not a multi-function device: functions 1-7 do not exist */
                if (func == 0 && !(pci_read((uint8_t)bus, (uint8_t)slot, 0, 0x0C) & 0x00800000)) break;
            }
    return 0;
}

struct find_ctx { uint16_t vendor, device; struct pci_device *out; };

static int match(const struct pci_device *d, void *arg) {
    struct find_ctx *c = arg;
    if (d->vendor != c->vendor || d->device != c->device) return 0;
    *c->out = *d;
    return 1;
}

int pci_find(uint16_t vendor, uint16_t device, struct pci_device *out) {
    struct find_ctx c = { vendor, device, out };
    return scan(match, &c);
}

uint32_t pci_bar(const struct pci_device *d, int n) {
    uint32_t bar = pci_read(d->bus, d->slot, d->func, (uint8_t)(0x10 + 4 * n));
    return (bar & 1) ? (bar & ~3u) : (bar & ~15u);      /* I/O port BAR : memory BAR */
}

static const char *class_name(uint8_t c, uint8_t sub) {
    switch (c) {
    case 0x01: return sub == 0x01 ? "IDE controller" : "storage controller";
    case 0x02: return "network controller";
    case 0x03: return "display controller";
    case 0x06: return sub == 0x00 ? "host bridge" : sub == 0x01 ? "ISA bridge" : "bridge";
    case 0x0C: return "serial bus controller";
    }
    return "other";
}

static int print_one(const struct pci_device *d, void *ctx) {
    (void)ctx;
    kprintf("  %02x:%02x.%u  %04x:%04x  %s\n", d->bus, d->slot, d->func, d->vendor, d->device,
            class_name(d->class_code, d->subclass));
    return 0;
}

void pci_list(void) {
    kprintf("  BUS:SL.F  VEND:DEV   CLASS\n");
    scan(print_one, 0);
}
