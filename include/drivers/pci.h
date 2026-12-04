/* pci.h - find devices on the PCI bus (configuration space via ports 0xCF8/0xCFC) */
#ifndef DRIVERS_PCI_H
#define DRIVERS_PCI_H
#include <stdint.h>

struct pci_device { uint8_t bus, slot, func; uint16_t vendor, device; uint8_t class_code, subclass; };

uint32_t pci_read(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset);   /* 32-bit register */
void     pci_write(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset, uint32_t value);
void     pci_enable_bus_master(const struct pci_device *d);   /* let it do DMA */
int      pci_find(uint16_t vendor, uint16_t device, struct pci_device *out);   /* 1 = found */
uint32_t pci_bar(const struct pci_device *d, int n);   /* base address register n, flag bits removed */
void     pci_list(void);                               /* print every device (lspci) */

#endif
