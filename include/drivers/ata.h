/* ata.h - IDE/ATA hard disk, primary master, PIO mode */
#ifndef DRIVERS_ATA_H
#define DRIVERS_ATA_H
#include <stdint.h>

#define ATA_SECTOR_SIZE 512

int      ata_init(void);                 /* 0 = a disk is attached */
int      ata_present(void);
uint32_t ata_sectors(void);              /* disk size in sectors */
const char *ata_model(void);
/* Read / write `count` (1-255) sectors starting at `lba`. 0 = ok, -1 = error */
int      ata_read(uint32_t lba, uint32_t count, void *buf);
int      ata_write(uint32_t lba, uint32_t count, const void *buf);

#endif
