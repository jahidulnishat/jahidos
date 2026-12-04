/* file.c - open files for user programs.
 *
 * Simple and safe: open() reads the WHOLE file into a kernel buffer,
 * read() and write() work on that buffer, and close() writes the whole
 * buffer back to the disk if it changed. So nothing reaches the disk
 * before close() (or exit(), which closes every file). A process that is
 * killed or crashes loses its unsaved changes; the disk stays consistent.
 * If two processes write the same file, the last close() wins.
 */
#include "kernel/file.h"
#include "kernel/syscall.h"
#include "fs/fat.h"
#include "mm/heap.h"
#include "lib/string.h"

struct file {
    char     path[FAT_PATH_MAX];
    int      flags;
    uint8_t *data;
    uint32_t size, capacity, pos;
    int      dirty;                      /* changed since open: save on close */
};

int file_open(const char *path, int flags, struct file **out) {
    if (!(flags & (O_READ | O_WRITE))) return FS_BAD_NAME;
    struct file *f = kmalloc(sizeof *f);
    if (!f) return FS_NO_MEMORY;
    memset(f, 0, sizeof *f);
    memcpy(f->path, path, strlen(path) + 1);
    f->flags = flags;

    struct fat_file info;
    int err = fat_stat(path, &info);
    if (err == FS_OK && info.is_dir) err = FS_IS_DIR;
    else if (err == FS_NOT_FOUND && (flags & O_CREATE)) {   /* a new, empty file */
        err = FS_OK;
        info.size = 0;
        f->dirty = 1;                    /* so close() creates it even if nothing is written */
    } else if (err == FS_OK && (flags & O_TRUNC)) {
        info.size = 0;
        f->dirty = 1;
    } else if (err == FS_OK && info.size > FILE_MAX_SIZE) err = FS_TOO_BIG;
    if (err) { kfree(f); return err; }

    f->capacity = info.size > 256 ? info.size : 256;
    f->data = kmalloc(f->capacity);
    if (!f->data) { kfree(f); return FS_NO_MEMORY; }
    if (info.size) {
        int n = fat_read(path, f->data, info.size);
        if (n < 0) { file_discard(f); return n; }
        f->size = (uint32_t)n;
    }
    if (flags & O_APPEND) f->pos = f->size;
    *out = f;
    return FS_OK;
}

int file_read(struct file *f, void *buf, uint32_t len) {
    if (!(f->flags & O_READ)) return FS_BAD_NAME;
    if (f->pos >= f->size) return 0;
    if (len > f->size - f->pos) len = f->size - f->pos;
    memcpy(buf, f->data + f->pos, len);
    f->pos += len;
    return (int)len;
}

int file_write(struct file *f, const void *buf, uint32_t len) {
    if (!(f->flags & O_WRITE)) return FS_BAD_NAME;
    if (f->flags & O_APPEND) f->pos = f->size;
    if (f->pos + len > FILE_MAX_SIZE || f->pos + len < f->pos) return FS_TOO_BIG;
    if (f->pos + len > f->capacity) {    /* grow the buffer: double it */
        uint32_t cap = f->capacity * 2;
        while (cap < f->pos + len) cap *= 2;
        if (cap > FILE_MAX_SIZE) cap = FILE_MAX_SIZE;
        uint8_t *bigger = kmalloc(cap);
        if (!bigger) return FS_NO_MEMORY;
        memcpy(bigger, f->data, f->size);
        kfree(f->data);
        f->data = bigger;
        f->capacity = cap;
    }
    if (f->pos > f->size) memset(f->data + f->size, 0, f->pos - f->size);   /* after a seek past the end */
    memcpy(f->data + f->pos, buf, len);
    f->pos += len;
    if (f->pos > f->size) f->size = f->pos;
    f->dirty = 1;
    return (int)len;
}

int file_seek(struct file *f, uint32_t pos) {
    if (pos > FILE_MAX_SIZE) return FS_TOO_BIG;
    f->pos = pos;
    return (int)pos;
}

uint32_t file_size(const struct file *f) { return f->size; }

int file_close(struct file *f) {
    int err = f->dirty ? fat_write(f->path, f->data, f->size) : FS_OK;
    file_discard(f);
    return err < 0 ? err : FS_OK;
}

void file_discard(struct file *f) {
    kfree(f->data);
    kfree(f);
}
