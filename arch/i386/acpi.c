/* acpi.c - just enough ACPI to find the processors.
 *
 * The BIOS leaves a "Root System Description Pointer" (RSDP, signature
 * "RSD PTR ") on a 16-byte boundary in the first KB of the EBDA or in
 * 0xE0000-0xFFFFF. It points to the RSDT, a list of physical addresses of
 * the other tables. The one we want is the MADT (signature "APIC"):
 *   header, local APIC address, flags, then variable-size entries;
 *   entry type 0 = one processor: ACPI id, APIC id, flags (bit 0 enabled,
 *   bit 1 "can be enabled").
 * Every table has a checksum: all its bytes add up to 0.
 *
 * All of these live in RAM below 768 MB, which the kernel maps at
 * P2V(phys), so we can read them directly.
 */
#include "arch/acpi.h"
#include "arch/memlayout.h"
#include "lib/string.h"

struct rsdp {
    char     signature[8];           /* "RSD PTR " */
    uint8_t  checksum;
    char     oem[6];
    uint8_t  revision;
    uint32_t rsdt;                   /* physical address of the RSDT */
} __attribute__((packed));

struct sdt_header {                  /* the start of every table */
    char     signature[4];
    uint32_t length;                 /* including this header */
    uint8_t  revision, checksum;
    char     oem[6], oem_table[8];
    uint32_t oem_revision, creator, creator_revision;
} __attribute__((packed));

struct madt {
    struct sdt_header h;
    uint32_t lapic;                  /* physical address of the local APIC */
    uint32_t flags;
    uint8_t  entries[];              /* type, length, ... */
} __attribute__((packed));

static int sum_ok(const void *p, uint32_t len) {
    uint8_t s = 0;
    for (uint32_t i = 0; i < len; i++) s += ((const uint8_t *)p)[i];
    return s == 0;
}

static const struct rsdp *scan(uint32_t from, uint32_t to) {
    for (uint32_t a = from; a + sizeof(struct rsdp) <= to; a += 16) {
        const struct rsdp *r = P2V(a);
        if (memcmp(r->signature, "RSD PTR ", 8) == 0 && sum_ok(r, 20)) return r;
    }
    return 0;
}

/* RAM the kernel maps: anything above it (a broken table) is not read */
static int readable(uint32_t phys, uint32_t len) {
    return phys >= 0x1000 && phys < KERNEL_PHYS_MAX && len < 0x10000 && phys + len < KERNEL_PHYS_MAX;
}

int acpi_find_cpus(struct acpi_cpus *out) {
    memset(out, 0, sizeof *out);
    uint32_t ebda = (uint32_t)*(const uint16_t *)P2V(0x40E) << 4;   /* BIOS data area: EBDA segment */
    const struct rsdp *rsdp = 0;
    if (ebda >= 0x80000 && ebda < 0xA0000) rsdp = scan(ebda, ebda + 1024);
    if (!rsdp) rsdp = scan(0xE0000, 0x100000);
    if (!rsdp || !readable(rsdp->rsdt, sizeof(struct sdt_header))) return 0;

    const struct sdt_header *rsdt = P2V(rsdp->rsdt);
    if (!readable(rsdp->rsdt, rsdt->length) || !sum_ok(rsdt, rsdt->length)) return 0;
    const uint32_t *tables = (const uint32_t *)(rsdt + 1);
    int n = (int)((rsdt->length - sizeof *rsdt) / 4);

    for (int i = 0; i < n; i++) {
        if (!readable(tables[i], sizeof(struct sdt_header))) continue;
        const struct madt *m = P2V(tables[i]);
        if (memcmp(m->h.signature, "APIC", 4) != 0) continue;
        if (!readable(tables[i], m->h.length) || !sum_ok(m, m->h.length)) return 0;

        out->lapic_phys = m->lapic;
        const uint8_t *e = m->entries, *end = (const uint8_t *)m + m->h.length;
        while (e + 2 <= end && e[1] >= 2 && e + e[1] <= end) {
            if (e[0] == 0 && e[1] >= 8 && (e[4] & 1) && out->count < MAX_CPUS)
                out->apic_id[out->count++] = e[3];          /* an enabled processor */
            e += e[1];
        }
        return out->count > 0;
    }
    return 0;
}
