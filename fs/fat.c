/* fat.c - a FAT16 filesystem driver (read and write, root directory only).
 *
 * Disk layout (all numbers come from the boot sector, the "BPB"):
 *   [boot sector][reserved][FAT 1][FAT 2][root directory][data clusters...]
 * The FAT ("file allocation table") has one 16-bit entry per cluster:
 *   0 = free, 0xFFF8+ = last cluster of a file, else = number of the next
 *   cluster of the same file. A file = a chain of clusters.
 * The root directory is an array of 32-byte entries: 8.3 name,
 * attributes, date/time, first cluster, size.
 *
 * We keep the whole FAT and the root directory in memory and write back
 * only the sectors that changed (to both FAT copies). The disk image is
 * made with mtools on Linux, so `mdir -i disk.img` shows our files too.
 *
 * One mutex (fs_lock) guards all of it: the in-memory FAT and directory,
 * and the ATA driver below. Every public function takes it.
 */
#include "fs/fat.h"
#include "drivers/ata.h"
#include "drivers/rtc.h"
#include "mm/heap.h"
#include "lib/string.h"
#include "kernel/sync.h"

#define ATTR_READONLY 0x01
#define ATTR_VOLUME   0x08
#define ATTR_DIR      0x10
#define ATTR_ARCHIVE  0x20
#define ATTR_LFN      0x0F        /* long-file-name pieces: we skip them */
#define ENTRY_FREE    0x00        /* first name byte: end of directory */
#define ENTRY_DELETED 0xE5
#define FAT_EOC       0xFFFF      /* end of chain (we write this) */
#define FAT_IS_END(c) ((c) >= 0xFFF8)

struct bpb {
    uint8_t  jump[3];
    char     oem[8];
    uint16_t bytes_per_sector;
    uint8_t  sectors_per_cluster;
    uint16_t reserved_sectors;
    uint8_t  fat_count;
    uint16_t root_entries;
    uint16_t total_sectors16;
    uint8_t  media;
    uint16_t sectors_per_fat;
    uint16_t sectors_per_track, heads;
    uint32_t hidden_sectors, total_sectors32;
    uint8_t  drive, reserved1, boot_sig;
    uint32_t serial;
    char     label[11];
    char     fs_type[8];
} __attribute__((packed));

struct dirent {
    char     name[11];            /* "NOTES   TXT" */
    uint8_t  attr, reserved, ctime_tenth;
    uint16_t ctime, cdate, adate, cluster_hi, mtime, mdate, cluster;
    uint32_t size;
} __attribute__((packed));

static int mounted;
static char label[12];
static uint32_t fat_lba, root_lba, data_lba;
static uint32_t fat_sectors, root_sectors, fat_count;
static uint32_t spc, cluster_bytes, clusters;
static uint16_t *fat;             /* the whole FAT, in memory */
static uint8_t  *fat_dirty;       /* one flag per FAT sector */
static struct dirent *root;       /* the whole root directory, in memory */
static uint32_t root_entries;

/* ---------------- helpers ---------------- */

static uint32_t cluster_lba(uint32_t c) { return data_lba + (c - 2) * spc; }

/* "notes.txt" -> "NOTES   TXT". Returns 0 if it is not a valid 8.3 name. */
static int to_83(const char *in, char out[11]) {
    memset(out, ' ', 11);
    int i = 0, n = 0;
    for (; in[i] && in[i] != '.'; i++, n++) {
        if (n >= 8) return 0;
        out[n] = in[i];
    }
    if (n == 0) return 0;
    if (in[i] == '.') {
        i++;
        for (n = 0; in[i]; i++, n++) {
            if (n >= 3 || in[i] == '.') return 0;
            out[8 + n] = in[i];
        }
    }
    for (int k = 0; k < 11; k++) {
        char c = out[k];
        if (c >= 'a' && c <= 'z') out[k] = c - 32;
        else if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' ||
                   c == '_' || c == '-' || c == '~')) return 0;
    }
    return 1;
}

/* "NOTES   TXT" -> "notes.txt" */
static void from_83(const char in[11], char out[13]) {
    int n = 0;
    for (int i = 0; i < 8 && in[i] != ' '; i++) out[n++] = in[i];
    if (in[8] != ' ') {
        out[n++] = '.';
        for (int i = 8; i < 11 && in[i] != ' '; i++) out[n++] = in[i];
    }
    out[n] = '\0';
    for (int i = 0; i < n; i++) if (out[i] >= 'A' && out[i] <= 'Z') out[i] += 32;
}

static int is_file_entry(const struct dirent *e) {
    uint8_t first = (uint8_t)e->name[0];
    return first != ENTRY_FREE && first != ENTRY_DELETED &&
           e->attr != ATTR_LFN && !(e->attr & ATTR_VOLUME);
}

static struct dirent *find(const char n83[11]) {
    for (uint32_t i = 0; i < root_entries; i++) {
        if ((uint8_t)root[i].name[0] == ENTRY_FREE) break;
        if (is_file_entry(&root[i]) && memcmp(root[i].name, n83, 11) == 0) return &root[i];
    }
    return 0;
}

static void set_fat(uint16_t c, uint16_t value) {
    fat[c] = value;
    fat_dirty[(c * 2) / ATA_SECTOR_SIZE] = 1;
}

static void free_chain(uint16_t c) {
    while (c >= 2 && c < clusters + 2) {
        uint16_t next = fat[c];
        set_fat(c, 0);
        if (FAT_IS_END(next)) break;
        c = next;
    }
}

/* Write changed FAT sectors (to every FAT copy) and the root directory */
static int flush(void) {
    for (uint32_t s = 0; s < fat_sectors; s++) {
        if (!fat_dirty[s]) continue;
        for (uint32_t copy = 0; copy < fat_count; copy++)
            if (ata_write(fat_lba + copy * fat_sectors + s, 1, (uint8_t *)fat + s * ATA_SECTOR_SIZE) < 0)
                return FS_IO_ERROR;
        fat_dirty[s] = 0;
    }
    for (uint32_t s = 0; s < root_sectors; s++)
        if (ata_write(root_lba + s, 1, (uint8_t *)root + s * ATA_SECTOR_SIZE) < 0) return FS_IO_ERROR;
    return FS_OK;
}

static void fill_info(const struct dirent *e, struct fat_file *f) {
    from_83(e->name, f->name);
    f->size   = e->size;
    f->is_dir = (e->attr & ATTR_DIR) != 0;
    f->year   = 1980 + (e->mdate >> 9);
    f->month  = (e->mdate >> 5) & 0x0F;
    f->day    = e->mdate & 0x1F;
    f->hour   = e->mtime >> 11;
    f->minute = (e->mtime >> 5) & 0x3F;
}

/* ---------------- public API ---------------- */

int fat_mount(void) {
    static uint8_t sector[ATA_SECTOR_SIZE];
    if (!ata_present() || ata_read(0, 1, sector) < 0) return FS_IO_ERROR;
    struct bpb *b = (struct bpb *)sector;

    /* sanity checks: never divide by zero or trust a broken boot sector */
    if (sector[510] != 0x55 || sector[511] != 0xAA || b->bytes_per_sector != ATA_SECTOR_SIZE ||
        b->sectors_per_cluster == 0 || (b->sectors_per_cluster & (b->sectors_per_cluster - 1)) ||
        b->fat_count == 0 || b->fat_count > 2 || b->root_entries == 0 || b->sectors_per_fat == 0)
        return FS_NOT_MOUNTED;

    uint32_t total = b->total_sectors16 ? b->total_sectors16 : b->total_sectors32;
    spc          = b->sectors_per_cluster;
    cluster_bytes = spc * ATA_SECTOR_SIZE;
    fat_count    = b->fat_count;
    fat_sectors  = b->sectors_per_fat;
    root_entries = b->root_entries;
    root_sectors = (root_entries * 32 + ATA_SECTOR_SIZE - 1) / ATA_SECTOR_SIZE;
    fat_lba      = b->reserved_sectors;
    root_lba     = fat_lba + fat_count * fat_sectors;
    data_lba     = root_lba + root_sectors;
    if (data_lba >= total) return FS_NOT_MOUNTED;
    clusters     = (total - data_lba) / spc;
    if (clusters < 4085 || clusters >= 65525) return FS_NOT_MOUNTED;   /* that would be FAT12 / FAT32 */
    if (fat_sectors * ATA_SECTOR_SIZE / 2 < clusters + 2) return FS_NOT_MOUNTED;

    fat       = kmalloc(fat_sectors * ATA_SECTOR_SIZE);
    fat_dirty = kmalloc(fat_sectors);
    root      = kmalloc(root_sectors * ATA_SECTOR_SIZE);
    if (!fat || !fat_dirty || !root) return FS_NO_MEMORY;
    memset(fat_dirty, 0, fat_sectors);

    for (uint32_t s = 0; s < fat_sectors; s += 255) {
        uint32_t n = fat_sectors - s < 255 ? fat_sectors - s : 255;
        if (ata_read(fat_lba + s, n, (uint8_t *)fat + s * ATA_SECTOR_SIZE) < 0) return FS_IO_ERROR;
    }
    if (ata_read(root_lba, root_sectors, root) < 0) return FS_IO_ERROR;

    memcpy(label, b->label, 11);
    for (int i = 10; i >= 0 && label[i] == ' '; i--) label[i] = '\0';
    mounted = 1;
    return FS_OK;
}

int fat_mounted(void) { return mounted; }
const char *fat_label(void) { return label; }

static void do_list(void (*fn)(const struct fat_file *f, void *ctx), void *ctx) {
    if (!mounted) return;
    struct fat_file f;
    for (uint32_t i = 0; i < root_entries; i++) {
        if ((uint8_t)root[i].name[0] == ENTRY_FREE) break;
        if (!is_file_entry(&root[i])) continue;
        fill_info(&root[i], &f);
        fn(&f, ctx);
    }
}

static int do_stat(const char *name, struct fat_file *out) {
    char n83[11];
    if (!mounted) return FS_NOT_MOUNTED;
    if (!to_83(name, n83)) return FS_BAD_NAME;
    struct dirent *e = find(n83);
    if (!e) return FS_NOT_FOUND;
    fill_info(e, out);
    return FS_OK;
}

static int do_read(const char *name, void *buf, uint32_t max) {
    char n83[11];
    if (!mounted) return FS_NOT_MOUNTED;
    if (!to_83(name, n83)) return FS_BAD_NAME;
    struct dirent *e = find(n83);
    if (!e || (e->attr & ATTR_DIR)) return FS_NOT_FOUND;
    if (e->size > max) return FS_TOO_BIG;

    uint8_t *tmp = kmalloc(cluster_bytes);
    if (!tmp) return FS_NO_MEMORY;
    uint32_t done = 0;
    uint16_t c = e->cluster;
    while (done < e->size) {
        if (c < 2 || c >= clusters + 2 || ata_read(cluster_lba(c), spc, tmp) < 0) {
            kfree(tmp);
            return FS_IO_ERROR;                  /* broken chain or disk error */
        }
        uint32_t n = e->size - done < cluster_bytes ? e->size - done : cluster_bytes;
        memcpy((uint8_t *)buf + done, tmp, n);
        done += n;
        c = fat[c];
    }
    kfree(tmp);
    return (int)done;
}

static int do_write(const char *name, const void *data, uint32_t len) {
    char n83[11];
    if (!mounted) return FS_NOT_MOUNTED;
    if (!to_83(name, n83)) return FS_BAD_NAME;

    struct dirent *e = find(n83);
    if (e) {
        if (e->attr & (ATTR_DIR | ATTR_READONLY)) return FS_BAD_NAME;
        free_chain(e->cluster);                  /* replace: drop the old data */
    } else {
        for (uint32_t i = 0; i < root_entries && !e; i++)
            if ((uint8_t)root[i].name[0] == ENTRY_FREE || (uint8_t)root[i].name[0] == ENTRY_DELETED)
                e = &root[i];
        if (!e) return FS_DIR_FULL;
    }

    uint8_t *tmp = kmalloc(cluster_bytes);
    if (!tmp) return FS_NO_MEMORY;

    /* build the cluster chain and write the data, one cluster at a time */
    uint16_t first = 0, prev = 0, search = 2;
    int err = FS_OK;
    for (uint32_t done = 0; done < len; done += cluster_bytes) {
        while (search < clusters + 2 && fat[search] != 0) search++;
        if (search >= clusters + 2) { err = FS_DISK_FULL; break; }
        uint16_t c = search++;
        set_fat(c, FAT_EOC);
        if (prev) set_fat(prev, c); else first = c;
        prev = c;

        uint32_t n = len - done < cluster_bytes ? len - done : cluster_bytes;
        memset(tmp, 0, cluster_bytes);
        memcpy(tmp, (const uint8_t *)data + done, n);
        if (ata_write(cluster_lba(c), spc, tmp) < 0) { err = FS_IO_ERROR; break; }
    }
    kfree(tmp);

    if (err != FS_OK) {                          /* undo: the file is gone, the FS stays valid */
        free_chain(first);
        e->name[0] = (char)ENTRY_DELETED;
        flush();
        return err;
    }

    struct rtc_time t;
    rtc_read(&t);
    memset(e, 0, sizeof *e);
    memcpy(e->name, n83, 11);
    e->attr    = ATTR_ARCHIVE;
    e->cluster = first;                          /* 0 for an empty file */
    e->size    = len;
    e->mtime   = e->ctime = (uint16_t)(t.hour << 11 | t.minute << 5 | t.second / 2);
    e->mdate   = e->cdate = e->adate = (uint16_t)((t.year - 1980) << 9 | t.month << 5 | t.day);
    return flush();
}

static int do_delete(const char *name) {
    char n83[11];
    if (!mounted) return FS_NOT_MOUNTED;
    if (!to_83(name, n83)) return FS_BAD_NAME;
    struct dirent *e = find(n83);
    if (!e || (e->attr & ATTR_DIR)) return FS_NOT_FOUND;
    free_chain(e->cluster);
    e->name[0] = (char)ENTRY_DELETED;
    return flush();
}

static void do_usage(uint32_t *total_bytes, uint32_t *free_bytes) {
    uint32_t free = 0;
    for (uint32_t c = 2; mounted && c < clusters + 2; c++) if (fat[c] == 0) free++;
    *total_bytes = mounted ? clusters * cluster_bytes : 0;
    *free_bytes  = free * cluster_bytes;
}

/* ---------------- public functions: each one holds the FS lock ---------------- */

static struct mutex fs_lock = MUTEX_INIT("fs");

void fat_list(void (*fn)(const struct fat_file *f, void *ctx), void *ctx) {
    mutex_lock(&fs_lock); do_list(fn, ctx); mutex_unlock(&fs_lock);
}
int fat_stat(const char *name, struct fat_file *out) {
    mutex_lock(&fs_lock); int r = do_stat(name, out); mutex_unlock(&fs_lock); return r;
}
int fat_read(const char *name, void *buf, uint32_t max) {
    mutex_lock(&fs_lock); int r = do_read(name, buf, max); mutex_unlock(&fs_lock); return r;
}
int fat_write(const char *name, const void *data, uint32_t len) {
    mutex_lock(&fs_lock); int r = do_write(name, data, len); mutex_unlock(&fs_lock); return r;
}
int fat_delete(const char *name) {
    mutex_lock(&fs_lock); int r = do_delete(name); mutex_unlock(&fs_lock); return r;
}
void fat_usage(uint32_t *total_bytes, uint32_t *free_bytes) {
    mutex_lock(&fs_lock); do_usage(total_bytes, free_bytes); mutex_unlock(&fs_lock);
}

const char *fat_strerror(int err) {
    switch (err) {
    case FS_OK:          return "ok";
    case FS_NOT_MOUNTED: return "no filesystem mounted";
    case FS_NOT_FOUND:   return "file not found";
    case FS_BAD_NAME:    return "bad file name (use 8.3 names like notes.txt)";
    case FS_DISK_FULL:   return "disk full";
    case FS_DIR_FULL:    return "directory full";
    case FS_IO_ERROR:    return "disk I/O error";
    case FS_TOO_BIG:     return "file too big";
    case FS_NO_MEMORY:   return "out of memory";
    }
    return "unknown error";
}
