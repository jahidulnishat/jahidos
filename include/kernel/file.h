/* file.h - open files of user processes (behind the file system calls) */
#ifndef KERNEL_FILE_H
#define KERNEL_FILE_H
#include <stdint.h>

#define FILE_MAX_SIZE (1024 * 1024)      /* a file is kept whole in memory while open */

struct file;

/* path must be absolute. flags: O_* from kernel/syscall.h. FS_* error or FS_OK. */
int  file_open(const char *path, int flags, struct file **out);
int  file_read(struct file *f, void *buf, uint32_t len);          /* bytes, 0 = end of file */
int  file_write(struct file *f, const void *buf, uint32_t len);   /* bytes, or FS_* error */
int  file_seek(struct file *f, uint32_t pos);                     /* new position */
uint32_t file_size(const struct file *f);
int  file_close(struct file *f);         /* saves it to the disk if it changed, then frees it */
void file_discard(struct file *f);       /* frees it WITHOUT saving (process killed) */

#endif
