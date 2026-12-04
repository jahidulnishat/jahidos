/* fat.h - FAT16 filesystem (root directory only) on the ATA disk */
#ifndef FS_FAT_H
#define FS_FAT_H
#include <stdint.h>

#define FS_OK          0
#define FS_NOT_MOUNTED -1
#define FS_NOT_FOUND   -2
#define FS_BAD_NAME    -3        /* not a valid 8.3 name */
#define FS_DISK_FULL   -4
#define FS_DIR_FULL    -5
#define FS_IO_ERROR    -6
#define FS_TOO_BIG     -7        /* file larger than the buffer */
#define FS_NO_MEMORY   -8

struct fat_file {
    char     name[13];           /* "notes.txt" (lower case, with dot) */
    uint32_t size;
    uint16_t year;
    uint8_t  month, day, hour, minute;
    int      is_dir;
};

int  fat_mount(void);                                  /* FS_OK if a FAT16 volume was found */
int  fat_mounted(void);
const char *fat_label(void);
/* Call fn for every file in the root directory */
void fat_list(void (*fn)(const struct fat_file *f, void *ctx), void *ctx);
int  fat_stat(const char *name, struct fat_file *out);
int  fat_read(const char *name, void *buf, uint32_t max);       /* bytes read, or FS_* error */
int  fat_write(const char *name, const void *data, uint32_t len);   /* create or replace */
int  fat_delete(const char *name);
void fat_usage(uint32_t *total_bytes, uint32_t *free_bytes);
const char *fat_strerror(int err);

#endif
