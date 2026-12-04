/* acpi.h - find the CPUs and the local APIC address in the ACPI tables */
#ifndef ARCH_ACPI_H
#define ARCH_ACPI_H
#include <stdint.h>

#define MAX_CPUS 8

struct acpi_cpus {
    int count;                       /* usable CPUs */
    uint8_t apic_id[MAX_CPUS];       /* local APIC id of each */
    uint32_t lapic_phys;             /* physical address of the local APICs' registers */
};

int acpi_find_cpus(struct acpi_cpus *out);   /* 1 = found a MADT, 0 = no ACPI */

#endif
