/* ata.c - read and write an IDE hard disk with PIO ("programmed I/O").
 *
 * The disk controller is driven through I/O ports 0x1F0-0x1F7. To read:
 * write the sector number (LBA, 28 bits), the sector count and the
 * command 0x20, then for each sector wait until the disk says "data
 * ready" (DRQ) and read 256 16-bit words from the data port. Writing is
 * the same with command 0x30, then a cache flush so data really lands.
 * We poll the status register instead of using IRQ 14: simple and fine
 * for an emulator. (Only the shell uses the disk, so no locking yet.)
 */
#include "drivers/ata.h"
#include "arch/io.h"

#define ATA_DATA      0x1F0
#define ATA_ERROR     0x1F1
#define ATA_COUNT     0x1F2
#define ATA_LBA_LO    0x1F3
#define ATA_LBA_MID   0x1F4
#define ATA_LBA_HI    0x1F5
#define ATA_DRIVE     0x1F6
#define ATA_STATUS    0x1F7          /* read */
#define ATA_COMMAND   0x1F7          /* write */
#define ATA_CONTROL   0x3F6          /* also "alternate status" when read */

#define ST_ERR  0x01
#define ST_DRQ  0x08
#define ST_DF   0x20
#define ST_BSY  0x80

#define CMD_READ     0x20
#define CMD_WRITE    0x30
#define CMD_FLUSH    0xE7
#define CMD_IDENTIFY 0xEC

static int present;
static uint32_t sectors;
static char model[41];

static inline uint16_t inw(uint16_t port) {
    uint16_t v; __asm__ volatile ("inw %1, %0" : "=a"(v) : "Nd"(port)); return v;
}
static inline void outw(uint16_t port, uint16_t v) {
    __asm__ volatile ("outw %0, %1" : : "a"(v), "Nd"(port));
}

/* Reading the alternate status 4 times = the 400 ns the disk needs */
static void delay400(void) { for (int i = 0; i < 4; i++) inb(ATA_CONTROL); }

/* Wait until not busy. With `need_drq`, also wait for "data ready". */
static int wait_ready(int need_drq) {
    for (uint32_t i = 0; i < 10000000; i++) {
        uint8_t s = inb(ATA_STATUS);
        if (s & ST_BSY) continue;
        if (s & (ST_ERR | ST_DF)) return -1;
        if (!need_drq || (s & ST_DRQ)) return 0;
    }
    return -1;                                   /* timeout */
}

static void select_lba(uint32_t lba, uint8_t count) {
    outb(ATA_DRIVE, 0xE0 | ((lba >> 24) & 0x0F)); /* master, LBA mode, top 4 bits */
    delay400();
    outb(ATA_COUNT, count);
    outb(ATA_LBA_LO,  lba & 0xFF);
    outb(ATA_LBA_MID, (lba >> 8) & 0xFF);
    outb(ATA_LBA_HI,  (lba >> 16) & 0xFF);
}

int ata_init(void) {
    outb(ATA_CONTROL, 0x02);                     /* nIEN: no interrupts, we poll */
    outb(ATA_DRIVE, 0xA0);                       /* select master */
    delay400();
    outb(ATA_COUNT, 0); outb(ATA_LBA_LO, 0); outb(ATA_LBA_MID, 0); outb(ATA_LBA_HI, 0);
    outb(ATA_COMMAND, CMD_IDENTIFY);
    if (inb(ATA_STATUS) == 0) return -1;         /* no drive at all */
    for (uint32_t i = 0; inb(ATA_STATUS) & ST_BSY; i++) if (i > 1000000) return -1;
    if (inb(ATA_LBA_MID) || inb(ATA_LBA_HI)) return -1;   /* not ATA (e.g. a CD-ROM) */
    if (wait_ready(1) < 0) return -1;

    uint16_t id[256];
    for (int i = 0; i < 256; i++) id[i] = inw(ATA_DATA);
    sectors = id[60] | (uint32_t)id[61] << 16;   /* words 60-61: LBA28 sector count */
    for (int i = 0; i < 20; i++) {               /* model: 40 chars, bytes swapped */
        model[2 * i] = (char)(id[27 + i] >> 8);
        model[2 * i + 1] = (char)(id[27 + i] & 0xFF);
    }
    for (int i = 39; i >= 0 && model[i] == ' '; i--) model[i] = '\0';
    present = sectors > 0;
    return present ? 0 : -1;
}

int      ata_present(void) { return present; }
uint32_t ata_sectors(void) { return sectors; }
const char *ata_model(void) { return model; }

int ata_read(uint32_t lba, uint32_t count, void *buf) {
    if (!present || count == 0 || count > 255 || lba + count > sectors) return -1;
    uint16_t *p = buf;
    select_lba(lba, (uint8_t)count);
    outb(ATA_COMMAND, CMD_READ);
    for (uint32_t s = 0; s < count; s++) {
        delay400();
        if (wait_ready(1) < 0) return -1;
        for (int i = 0; i < 256; i++) *p++ = inw(ATA_DATA);
    }
    return 0;
}

int ata_write(uint32_t lba, uint32_t count, const void *buf) {
    if (!present || count == 0 || count > 255 || lba + count > sectors) return -1;
    const uint16_t *p = buf;
    select_lba(lba, (uint8_t)count);
    outb(ATA_COMMAND, CMD_WRITE);
    for (uint32_t s = 0; s < count; s++) {
        delay400();
        if (wait_ready(1) < 0) return -1;
        for (int i = 0; i < 256; i++) outw(ATA_DATA, *p++);
    }
    outb(ATA_COMMAND, CMD_FLUSH);                /* make sure it is really stored */
    return wait_ready(0);
}
