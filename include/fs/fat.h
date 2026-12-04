/* fat.h - FAT16 filesystem on the ATA disk: subdirectories and long names.
 *
 * Paths are absolute: "/docs/my notes.txt". (A path without a leading
 * '/' is taken from the root too.) Use path_resolve() in fs/path.h to
 * turn "../a" + a current directory into such a path first. Names are
 * matched without case, by long name or by 8.3 short name.
 */
#ifndef FS_FAT_H
#define FS_FAT_H
#include <stdint.h>

#define FAT_NAME_MAX   64        /* longest name we create, with the '\0' */
#define FAT_PATH_MAX   128       /* longest path, with the '\0' */

#define FS_OK          0
#define FS_NOT_MOUNTED -1
#define FS_NOT_FOUND   -2
#define FS_BAD_NAME    -3        /* empty, too long, or a character FAT does not allow */
#define FS_DISK_FULL   -4
#define FS_DIR_FULL    -5        /* the root directory has a fixed size */
#define FS_IO_ERROR    -6
#define FS_TOO_BIG     -7        /* file larger than the buffer */
#define FS_NO_MEMORY   -8
#define FS_NOT_DIR     -9        /* a part of the path is a file */
#define FS_IS_DIR      -10       /* expected a file, found a directory */
#define FS_NOT_EMPTY   -11       /* rmdir of a directory with files in it */
#define FS_EXISTS      -12

struct fat_file {
    char     name[FAT_NAME_MAX]; /* long name if there is one, else "notes.txt" */
    char     short_name[13];     /* the 8.3 name, "LONGNA~1.TXT" */
    uint32_t size;
    uint16_t year;
    uint8_t  month, day, hour, minute;
    int      is_dir;
};

int  fat_mount(void);                                  /* FS_OK if a FAT16 volume was found */
int  fat_mounted(void);
const char *fat_label(void);

/* Call fn for every entry of a directory ("." and ".." are skipped) */
int  fat_list(const char *dir, void (*fn)(const struct fat_file *f, void *ctx), void *ctx);
int  fat_stat(const char *path, struct fat_file *out);           /* "/" works too */
int  fat_read(const char *path, void *buf, uint32_t max);         /* bytes read, or FS_* error */
int  fat_write(const char *path, const void *data, uint32_t len); /* create or replace a file */
int  fat_mkdir(const char *path);
int  fat_delete(const char *path);                                /* a file or an EMPTY directory */
void fat_usage(uint32_t *total_bytes, uint32_t *free_bytes);
const char *fat_strerror(int err);

#endif
