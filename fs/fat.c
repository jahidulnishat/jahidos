/* fat.c - a FAT16 filesystem driver: read, write, subdirectories, long names.
 *
 * Disk layout (all numbers come from the boot sector, the "BPB"):
 *   [boot sector][reserved][FAT 1][FAT 2][root directory][data clusters...]
 * The FAT ("file allocation table") has one 16-bit entry per cluster:
 *   0 = free, 0xFFF8+ = last cluster of a file, else = number of the next
 *   cluster of the same file. A file = a chain of clusters.
 * A directory is an array of 32-byte entries: 8.3 name, attributes,
 * date/time, first cluster, size. The root directory has a fixed place
 * and size; every other directory is stored like a file (a cluster chain)
 * and starts with the entries "." (itself) and ".." (its parent).
 *
 * Long file names (VFAT): a name that does not fit 8.3 gets a made-up
 * short name ("MY NOTES.TXT" -> "MYNOTE~1.TXT") plus extra entries just
 * before it, each holding 13 characters of the long name, last part first.
 * Old systems ignore them (their attribute is the impossible 0x0F).
 *
 * We keep the whole FAT and the root directory in memory and write back
 * only the FAT sectors that changed (to both FAT copies). A subdirectory
 * is read into memory when a path walks through it. The disk image is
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
#define ATTR_LFN      0x0F        /* a piece of a long file name */
#define ENTRY_FREE    0x00        /* first name byte: end of directory */
#define ENTRY_DELETED 0xE5
#define LFN_LAST      0x40        /* order byte: the last piece (stored first) */
#define LFN_CHARS     13          /* characters per long-name entry */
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

/* Where the 13 UCS-2 characters sit inside a long-name entry (byte offsets) */
static const uint8_t lfn_offset[LFN_CHARS] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };

/* A directory loaded in memory */
struct dir {
    uint16_t cluster;             /* first cluster; 0 = the root directory */
    struct dirent *e;             /* all its entries */
    uint32_t count;
};

/* One name found in a directory */
struct slot {
    uint32_t first;               /* first entry that belongs to it (long-name pieces) */
    uint32_t index;               /* its 8.3 entry */
    char name[FAT_NAME_MAX];
};

static int mounted;
static char label[12];
static uint32_t fat_lba, root_lba, data_lba;
static uint32_t fat_sectors, root_sectors, fat_count;
static uint32_t spc, cluster_bytes, clusters;
static uint16_t *fat;             /* the whole FAT, in memory */
static uint8_t  *fat_dirty;       /* one flag per FAT sector */
static struct dirent *root;       /* the whole root directory, in memory */
static uint32_t root_entries;

/* ---------------- names ---------------- */

static uint32_t cluster_lba(uint32_t c) { return data_lba + (c - 2) * spc; }
static int valid_cluster(uint32_t c) { return c >= 2 && c < clusters + 2; }
static char upper(char c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
static int short_char_ok(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '~';
}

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
        out[k] = upper(out[k]);
        if (out[k] != ' ' && !short_char_ok(out[k])) return 0;
    }
    return 1;
}

/* "NOTES   TXT" -> "notes.txt" (lower case, like most systems show it) */
static void from_83(const char in[11], char out[13], int lower) {
    int n = 0;
    for (int i = 0; i < 8 && in[i] != ' '; i++) out[n++] = in[i];
    if (in[8] != ' ') {
        out[n++] = '.';
        for (int i = 8; i < 11 && in[i] != ' '; i++) out[n++] = in[i];
    }
    out[n] = '\0';
    if (lower) for (int i = 0; i < n; i++) if (out[i] >= 'A' && out[i] <= 'Z') out[i] += 32;
}

/* A name we are willing to create: printable, no / \ : * ? " < > |,
 * not "." or "..", no space or dot at the end. */
static int valid_long_name(const char *s) {
    int n = (int)strlen(s);
    if (n == 0 || n >= FAT_NAME_MAX || s[n - 1] == ' ' || s[n - 1] == '.') return 0;
    for (int i = 0; i < n; i++) {
        char c = s[i];
        if (c < 32 || c > 126) return 0;
        for (const char *bad = "/\\:*?\"<>|"; *bad; bad++) if (c == *bad) return 0;
    }
    return 1;
}

static int name_equal(const char *a, const char *b) {     /* without case */
    while (*a && upper(*a) == upper(*b)) { a++; b++; }
    return upper(*a) == upper(*b);
}

static uint8_t short_checksum(const char n83[11]) {
    uint8_t sum = 0;
    for (int i = 0; i < 11; i++) sum = (uint8_t)(((sum & 1) << 7) + (sum >> 1) + (uint8_t)n83[i]);
    return sum;
}

/* ---------------- FAT chains ---------------- */

static void set_fat(uint16_t c, uint16_t value) {
    fat[c] = value;
    fat_dirty[(c * 2) / ATA_SECTOR_SIZE] = 1;
}

static void free_chain(uint16_t c) {
    for (uint32_t n = 0; valid_cluster(c) && n < clusters; n++) {
        uint16_t next = fat[c];
        set_fat(c, 0);
        if (FAT_IS_END(next)) break;
        c = next;
    }
}

/* A free cluster, marked as the end of a chain. 0 if the disk is full. */
static uint16_t alloc_cluster(void) {
    static uint16_t hint = 2;                    /* start looking where we stopped */
    for (uint32_t i = 0; i < clusters; i++) {
        uint16_t c = (uint16_t)(2 + (hint - 2 + i) % clusters);
        if (fat[c] == 0) { set_fat(c, FAT_EOC); hint = c; return c; }
    }
    return 0;
}

/* Write the changed FAT sectors, to every FAT copy */
static int flush_fat(void) {
    for (uint32_t s = 0; s < fat_sectors; s++) {
        if (!fat_dirty[s]) continue;
        for (uint32_t copy = 0; copy < fat_count; copy++)
            if (ata_write(fat_lba + copy * fat_sectors + s, 1, (uint8_t *)fat + s * ATA_SECTOR_SIZE) < 0)
                return FS_IO_ERROR;
        fat_dirty[s] = 0;
    }
    return FS_OK;
}

/* ---------------- directories ---------------- */

static int dir_open(uint16_t cluster, struct dir *d) {
    d->cluster = cluster;
    if (cluster == 0) { d->e = root; d->count = root_entries; return FS_OK; }
    uint32_t n = 0;                              /* count the clusters (never trust the chain) */
    for (uint16_t c = cluster; ; c = fat[c]) {
        if (!valid_cluster(c) || n >= clusters) return FS_IO_ERROR;
        n++;
        if (FAT_IS_END(fat[c])) break;
    }
    d->e = kmalloc(n * cluster_bytes);
    if (!d->e) return FS_NO_MEMORY;
    d->count = n * cluster_bytes / sizeof(struct dirent);
    uint16_t c = cluster;
    for (uint32_t i = 0; i < n; i++, c = fat[c])
        if (ata_read(cluster_lba(c), spc, (uint8_t *)d->e + i * cluster_bytes) < 0) {
            kfree(d->e);
            return FS_IO_ERROR;
        }
    return FS_OK;
}

static void dir_close(struct dir *d) {
    if (d->cluster) kfree(d->e);
    d->e = 0;
}

/* Write the directory back to the disk (and the FAT, which may have changed too) */
static int dir_save(struct dir *d) {
    if (flush_fat() < 0) return FS_IO_ERROR;
    if (d->cluster == 0)
        return ata_write(root_lba, root_sectors, root) < 0 ? FS_IO_ERROR : FS_OK;
    uint16_t c = d->cluster;
    for (uint32_t i = 0; i < d->count * sizeof(struct dirent) / cluster_bytes; i++, c = fat[c])
        if (ata_write(cluster_lba(c), spc, (uint8_t *)d->e + i * cluster_bytes) < 0) return FS_IO_ERROR;
    return FS_OK;
}

/* Make a subdirectory one cluster bigger (the root cannot grow) */
static int dir_grow(struct dir *d) {
    if (d->cluster == 0) return FS_DIR_FULL;
    uint32_t old_bytes = d->count * sizeof(struct dirent);
    struct dirent *bigger = kmalloc(old_bytes + cluster_bytes);
    if (!bigger) return FS_NO_MEMORY;
    uint16_t c = alloc_cluster();
    if (!c) { kfree(bigger); return FS_DISK_FULL; }
    uint16_t last = d->cluster;
    while (!FAT_IS_END(fat[last])) last = fat[last];
    set_fat(last, c);
    memcpy(bigger, d->e, old_bytes);
    memset((uint8_t *)bigger + old_bytes, 0, cluster_bytes);
    kfree(d->e);
    d->e = bigger;
    d->count += cluster_bytes / sizeof(struct dirent);
    return FS_OK;
}

/* Copy the characters of one long-name piece into name[] */
static void lfn_take(const uint8_t *b, char *name) {
    int base = ((b[0] & 0x1F) - 1) * LFN_CHARS;
    for (int k = 0; k < LFN_CHARS; k++) {
        uint16_t ch = (uint16_t)(b[lfn_offset[k]] | b[lfn_offset[k] + 1] << 8);
        if (ch == 0 || ch == 0xFFFF) break;
        if (base + k < FAT_NAME_MAX - 1) name[base + k] = ch < 128 ? (char)ch : '?';
    }
}

/* The next name in the directory at or after *pos. Collects the long-name
 * pieces in front of an 8.3 entry and uses them if they are complete and
 * their checksum matches the 8.3 name. Returns 0 at the end. */
static int dir_next(struct dir *d, uint32_t *pos, struct slot *s) {
    int expect = 0, complete = 0;
    uint8_t sum = 0;
    uint32_t lfn_first = 0;
    for (uint32_t i = *pos; i < d->count; i++) {
        const uint8_t *b = (const uint8_t *)&d->e[i];
        if (b[0] == ENTRY_FREE) break;
        if (b[0] == ENTRY_DELETED) { expect = complete = 0; continue; }
        if (d->e[i].attr == ATTR_LFN) {
            int order = b[0] & 0x1F;
            if (b[0] & LFN_LAST) {               /* the start of a new long name */
                expect = order; sum = b[13]; lfn_first = i;
                memset(s->name, 0, FAT_NAME_MAX);
            }
            if (order == 0 || order != expect || b[13] != sum) { expect = complete = 0; continue; }
            lfn_take(b, s->name);
            complete = (--expect == 0);
            continue;
        }
        if (d->e[i].attr & ATTR_VOLUME) { expect = complete = 0; continue; }

        s->index = i;
        if (complete && short_checksum(d->e[i].name) == sum) s->first = lfn_first;
        else { s->first = i; from_83(d->e[i].name, s->name, 1); }
        *pos = i + 1;
        return 1;
    }
    *pos = d->count;
    return 0;
}

static int is_dot_entry(const struct dirent *e) { return e->name[0] == '.'; }

/* Find a name (long or 8.3, without case) */
static int dir_find(struct dir *d, const char *name, struct slot *s) {
    char n83[11];
    int has83 = to_83(name, n83);
    uint32_t pos = 0;
    while (dir_next(d, &pos, s))
        if (name_equal(s->name, name) || (has83 && memcmp(d->e[s->index].name, n83, 11) == 0))
            return 1;
    return 0;
}

static int short_name_taken(struct dir *d, const char n83[11]) {
    for (uint32_t i = 0; i < d->count; i++) {
        uint8_t first = (uint8_t)d->e[i].name[0];
        if (first == ENTRY_FREE) break;
        if (first != ENTRY_DELETED && d->e[i].attr != ATTR_LFN && memcmp(d->e[i].name, n83, 11) == 0)
            return 1;
    }
    return 0;
}

/* Invent a unique 8.3 name for a long name, like Windows does:
 * "my notes.txt" -> "MYNOTE~1.TXT", ~2, ~3, ~4, and after that a hash
 * of the long name so big directories never run out: "MY3F2A~1.TXT". */
static int make_short_name(struct dir *d, const char *name, char n83[11]) {
    const char *dot = 0;
    for (const char *p = name; *p; p++) if (*p == '.' && p != name) dot = p;
    char base[6];
    int nb = 0;
    for (const char *p = name; *p && p != dot && nb < 6; p++) {
        char c = upper(*p);
        if (c == ' ' || c == '.') continue;
        base[nb++] = short_char_ok(c) ? c : '_';
    }
    if (nb == 0) base[nb++] = '_';
    memset(n83, ' ', 11);
    for (int i = 0, n = 0; dot && dot[1 + i] && n < 3; i++) {
        char c = upper(dot[1 + i]);
        if (c != ' ' && c != '.') n83[8 + n++] = short_char_ok(c) ? c : '_';
    }
    uint32_t hash = 2166136261u;                 /* FNV-1a of the long name */
    for (const char *p = name; *p; p++) hash = (hash ^ (uint8_t)*p) * 16777619u;

    for (int attempt = 1; attempt < 1000; attempt++) {
        char stem[8];
        int ns = 0;
        if (attempt <= 4) {                      /* BASENA~1 .. BASENA~4 */
            for (int i = 0; i < nb; i++) stem[ns++] = base[i];
            stem[ns++] = '~';
            stem[ns++] = (char)('0' + attempt);
        } else {                                 /* BA + 4 hex digits + ~1..~9 */
            uint32_t h = (hash + (uint32_t)(attempt / 9) * 40503u) & 0xFFFF;
            for (int i = 0; i < nb && i < 2; i++) stem[ns++] = base[i];
            for (int i = 3; i >= 0; i--) stem[ns++] = "0123456789ABCDEF"[(h >> (4 * i)) & 0xF];
            stem[ns++] = '~';
            stem[ns++] = (char)('1' + attempt % 9);
        }
        for (int i = 0; i < 8; i++) n83[i] = i < ns ? stem[i] : ' ';
        if (!short_name_taken(d, n83)) return 1;
    }
    return 0;
}

static void stamp(struct dirent *e) {            /* set the modified time to now */
    struct rtc_time t;
    rtc_read_local(&t);                 /* FAT stores local time, like Windows */
    e->mtime = (uint16_t)(t.hour << 11 | t.minute << 5 | t.second / 2);
    e->mdate = (uint16_t)((t.year - 1980) << 9 | t.month << 5 | t.day);
    e->adate = e->mdate;
}

/* Add a new name to the directory: long-name pieces (if needed) + the 8.3 entry */
static int dir_add(struct dir *d, const char *name, uint8_t attr, struct slot *s) {
    if (!valid_long_name(name)) return FS_BAD_NAME;
    char n83[11];
    int pieces = 0, len = (int)strlen(name);
    int has_upper = 0;
    for (const char *p = name; *p; p++) if (*p >= 'A' && *p <= 'Z') has_upper = 1;
    if (!to_83(name, n83) || has_upper) {        /* keep the exact name in long-name entries */
        if (!to_83(name, n83) && !make_short_name(d, name, n83)) return FS_EXISTS;
        pieces = (len + LFN_CHARS - 1) / LFN_CHARS;
    }

    /* find (or make) `pieces + 1` free entries in a row */
    uint32_t need = (uint32_t)pieces + 1, run = 0, start = 0;
    for (;;) {
        for (uint32_t i = 0; i < d->count && run < need; i++) {
            uint8_t first = (uint8_t)d->e[i].name[0];
            if (first == ENTRY_FREE || first == ENTRY_DELETED) { if (run++ == 0) start = i; }
            else run = 0;
        }
        if (run >= need) break;
        int err = dir_grow(d);
        if (err) return err;
        run = 0;
    }

    uint8_t sum = short_checksum(n83);
    for (int k = 0; k < pieces; k++) {           /* the last piece is stored first */
        int order = pieces - k;
        uint8_t *b = (uint8_t *)&d->e[start + (uint32_t)k];
        memset(b, 0, sizeof(struct dirent));
        b[0]  = (uint8_t)(order | (k == 0 ? LFN_LAST : 0));
        b[11] = ATTR_LFN;
        b[13] = sum;
        for (int j = 0; j < LFN_CHARS; j++) {
            int at = (order - 1) * LFN_CHARS + j;
            uint16_t ch = at < len ? (uint8_t)name[at] : at == len ? 0 : 0xFFFF;
            b[lfn_offset[j]] = (uint8_t)ch;
            b[lfn_offset[j] + 1] = (uint8_t)(ch >> 8);
        }
    }
    struct dirent *e = &d->e[start + (uint32_t)pieces];
    memset(e, 0, sizeof *e);
    memcpy(e->name, n83, 11);
    e->attr = attr;
    stamp(e);
    e->ctime = e->mtime;
    e->cdate = e->mdate;
    s->first = start;
    s->index = start + (uint32_t)pieces;
    memcpy(s->name, name, (size_t)len + 1);
    return FS_OK;
}

static void dir_remove(struct dir *d, const struct slot *s) {
    for (uint32_t i = s->first; i <= s->index; i++) d->e[i].name[0] = (char)ENTRY_DELETED;
}

/* Walk the path to the directory holding its last part. Returns that
 * directory opened in *d and the last part in name ("" for "/"). */
static int walk(const char *path, struct dir *d, char name[FAT_NAME_MAX]) {
    if (!mounted) return FS_NOT_MOUNTED;
    dir_open(0, d);
    for (;;) {
        while (*path == '/') path++;
        int n = 0;
        while (*path && *path != '/') {
            if (n >= FAT_NAME_MAX - 1) { dir_close(d); return FS_BAD_NAME; }
            name[n++] = *path++;
        }
        name[n] = '\0';
        while (*path == '/') path++;
        if (!*path) return FS_OK;                /* `name` is the last part */

        struct slot s;
        if (!dir_find(d, name, &s)) { dir_close(d); return FS_NOT_FOUND; }
        struct dirent *e = &d->e[s.index];
        if (!(e->attr & ATTR_DIR)) { dir_close(d); return FS_NOT_DIR; }
        uint16_t next = e->cluster;              /* 0 = ".." back to the root */
        dir_close(d);
        int err = dir_open(next, d);
        if (err) return err;
    }
}

static void fill_info(const struct dirent *e, const char *name, struct fat_file *f) {
    memcpy(f->name, name, FAT_NAME_MAX);
    f->name[FAT_NAME_MAX - 1] = '\0';
    from_83(e->name, f->short_name, 0);
    f->size   = e->size;
    f->is_dir = (e->attr & ATTR_DIR) != 0;
    f->year   = 1980 + (e->mdate >> 9);
    f->month  = (e->mdate >> 5) & 0x0F;
    f->day    = e->mdate & 0x1F;
    f->hour   = e->mtime >> 11;
    f->minute = (e->mtime >> 5) & 0x3F;
}

/* Write data into a new cluster chain. *first = 0 for an empty file. */
static int write_chain(const void *data, uint32_t len, uint16_t *first) {
    *first = 0;
    if (len == 0) return FS_OK;
    uint8_t *tmp = kmalloc(cluster_bytes);
    if (!tmp) return FS_NO_MEMORY;
    uint16_t prev = 0;
    int err = FS_OK;
    for (uint32_t done = 0; done < len; done += cluster_bytes) {
        uint16_t c = alloc_cluster();
        if (!c) { err = FS_DISK_FULL; break; }
        if (prev) set_fat(prev, c); else *first = c;
        prev = c;
        uint32_t n = len - done < cluster_bytes ? len - done : cluster_bytes;
        memset(tmp, 0, cluster_bytes);
        memcpy(tmp, (const uint8_t *)data + done, n);
        if (ata_write(cluster_lba(c), spc, tmp) < 0) { err = FS_IO_ERROR; break; }
    }
    kfree(tmp);
    if (err != FS_OK) { free_chain(*first); *first = 0; }
    return err;
}

/* ---------------- mounting ---------------- */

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

/* ---------------- the operations (called with fs_lock held) ---------------- */

static int do_list(const char *path, void (*fn)(const struct fat_file *f, void *ctx), void *ctx) {
    struct dir d;
    char name[FAT_NAME_MAX];
    int err = walk(path, &d, name);
    if (err) return err;
    if (name[0]) {                               /* not "/": open the directory itself */
        struct slot s;
        if (!dir_find(&d, name, &s)) { dir_close(&d); return FS_NOT_FOUND; }
        struct dirent *e = &d.e[s.index];
        if (!(e->attr & ATTR_DIR)) { dir_close(&d); return FS_NOT_DIR; }
        uint16_t c = e->cluster;
        dir_close(&d);
        if ((err = dir_open(c, &d))) return err;
    }
    struct slot s;
    struct fat_file f;
    uint32_t pos = 0;
    while (dir_next(&d, &pos, &s)) {
        if (is_dot_entry(&d.e[s.index])) continue;
        fill_info(&d.e[s.index], s.name, &f);
        fn(&f, ctx);
    }
    dir_close(&d);
    return FS_OK;
}

static int do_stat(const char *path, struct fat_file *out) {
    struct dir d;
    char name[FAT_NAME_MAX];
    int err = walk(path, &d, name);
    if (err) return err;
    if (!name[0]) {                              /* the root directory */
        memset(out, 0, sizeof *out);
        out->name[0] = '/';
        out->is_dir = 1;
        return FS_OK;
    }
    struct slot s;
    if (dir_find(&d, name, &s)) fill_info(&d.e[s.index], s.name, out);
    else err = FS_NOT_FOUND;
    dir_close(&d);
    return err;
}

static int do_read(const char *path, void *buf, uint32_t max) {
    struct dir d;
    char name[FAT_NAME_MAX];
    int err = walk(path, &d, name);
    if (err) return err;
    struct slot s;
    if (!name[0]) err = FS_IS_DIR;
    else if (!dir_find(&d, name, &s)) err = FS_NOT_FOUND;
    else if (d.e[s.index].attr & ATTR_DIR) err = FS_IS_DIR;
    else if (d.e[s.index].size > max) err = FS_TOO_BIG;
    if (err) { dir_close(&d); return err; }
    uint32_t size = d.e[s.index].size;
    uint16_t c = d.e[s.index].cluster;
    dir_close(&d);

    uint8_t *tmp = kmalloc(cluster_bytes);
    if (!tmp) return FS_NO_MEMORY;
    uint32_t done = 0;
    while (done < size) {
        if (!valid_cluster(c) || ata_read(cluster_lba(c), spc, tmp) < 0) {
            kfree(tmp);
            return FS_IO_ERROR;                  /* broken chain or disk error */
        }
        uint32_t n = size - done < cluster_bytes ? size - done : cluster_bytes;
        memcpy((uint8_t *)buf + done, tmp, n);
        done += n;
        c = fat[c];
    }
    kfree(tmp);
    return (int)done;
}

static int do_write(const char *path, const void *data, uint32_t len) {
    struct dir d;
    char name[FAT_NAME_MAX];
    int err = walk(path, &d, name);
    if (err) return err;
    struct slot s;
    int is_new = 0;
    if (!name[0]) err = FS_IS_DIR;
    else if (dir_find(&d, name, &s)) {
        struct dirent *e = &d.e[s.index];
        if (e->attr & ATTR_DIR) err = FS_IS_DIR;
        else if (e->attr & ATTR_READONLY) err = FS_BAD_NAME;
        else { free_chain(e->cluster); e->cluster = 0; e->size = 0; }   /* replace the old data */
    } else {
        err = dir_add(&d, name, ATTR_ARCHIVE, &s);
        is_new = 1;
    }
    if (err) { dir_close(&d); return err; }

    uint16_t first;
    err = write_chain(data, len, &first);
    struct dirent *e = &d.e[s.index];
    if (err) {
        if (is_new) dir_remove(&d, &s);          /* undo: the FS stays valid */
    } else {
        e->cluster = first;
        e->size = len;
        stamp(e);
    }
    int save = dir_save(&d);
    dir_close(&d);
    return err ? err : save;
}

static int do_mkdir(const char *path) {
    struct dir d;
    char name[FAT_NAME_MAX];
    int err = walk(path, &d, name);
    if (err) return err;
    struct slot s;
    if (!name[0] || dir_find(&d, name, &s)) { dir_close(&d); return FS_EXISTS; }

    uint8_t *block = kmalloc(cluster_bytes);
    uint16_t c = block ? alloc_cluster() : 0;
    if (!c) { kfree(block); dir_close(&d); return block ? FS_DISK_FULL : FS_NO_MEMORY; }
    err = dir_add(&d, name, ATTR_DIR, &s);
    if (err) { set_fat(c, 0); kfree(block); dir_close(&d); return err; }
    struct dirent *e = &d.e[s.index];
    e->cluster = c;
    /* the new directory: "." = itself, ".." = the parent (0 = root) */
    memset(block, 0, cluster_bytes);
    struct dirent *dot = (struct dirent *)block;
    dot[0] = *e;
    memcpy(dot[0].name, ".          ", 11);
    dot[1] = *e;
    memcpy(dot[1].name, "..         ", 11);
    dot[1].cluster = d.cluster;
    if (ata_write(cluster_lba(c), spc, block) < 0) {
        set_fat(c, 0);
        dir_remove(&d, &s);
        err = FS_IO_ERROR;
    }
    kfree(block);
    int save = dir_save(&d);
    dir_close(&d);
    return err ? err : save;
}

static int do_delete(const char *path) {
    struct dir d;
    char name[FAT_NAME_MAX];
    int err = walk(path, &d, name);
    if (err) return err;
    struct slot s;
    if (!name[0]) err = FS_BAD_NAME;
    else if (!dir_find(&d, name, &s)) err = FS_NOT_FOUND;
    else if (d.e[s.index].attr & ATTR_DIR) {     /* only an empty directory */
        struct dir sub;
        if (!(err = dir_open(d.e[s.index].cluster, &sub))) {
            struct slot inner;
            uint32_t pos = 0;
            while (dir_next(&sub, &pos, &inner))
                if (!is_dot_entry(&sub.e[inner.index])) { err = FS_NOT_EMPTY; break; }
            dir_close(&sub);
        }
    }
    if (err) { dir_close(&d); return err; }
    free_chain(d.e[s.index].cluster);
    dir_remove(&d, &s);
    err = dir_save(&d);
    dir_close(&d);
    return err;
}

static void do_usage(uint32_t *total_bytes, uint32_t *free_bytes) {
    uint32_t free = 0;
    for (uint32_t c = 2; mounted && c < clusters + 2; c++) if (fat[c] == 0) free++;
    *total_bytes = mounted ? clusters * cluster_bytes : 0;
    *free_bytes  = free * cluster_bytes;
}

/* ---------------- public functions: each one holds the FS lock ---------------- */

static struct mutex fs_lock = MUTEX_INIT("fs");

int fat_list(const char *dir, void (*fn)(const struct fat_file *f, void *ctx), void *ctx) {
    mutex_lock(&fs_lock); int r = do_list(dir, fn, ctx); mutex_unlock(&fs_lock); return r;
}
int fat_stat(const char *path, struct fat_file *out) {
    mutex_lock(&fs_lock); int r = do_stat(path, out); mutex_unlock(&fs_lock); return r;
}
int fat_read(const char *path, void *buf, uint32_t max) {
    mutex_lock(&fs_lock); int r = do_read(path, buf, max); mutex_unlock(&fs_lock); return r;
}
int fat_write(const char *path, const void *data, uint32_t len) {
    mutex_lock(&fs_lock); int r = do_write(path, data, len); mutex_unlock(&fs_lock); return r;
}
int fat_mkdir(const char *path) {
    mutex_lock(&fs_lock); int r = do_mkdir(path); mutex_unlock(&fs_lock); return r;
}
int fat_delete(const char *path) {
    mutex_lock(&fs_lock); int r = do_delete(path); mutex_unlock(&fs_lock); return r;
}
void fat_usage(uint32_t *total_bytes, uint32_t *free_bytes) {
    mutex_lock(&fs_lock); do_usage(total_bytes, free_bytes); mutex_unlock(&fs_lock);
}

const char *fat_strerror(int err) {
    switch (err) {
    case FS_OK:          return "ok";
    case FS_NOT_MOUNTED: return "no filesystem mounted";
    case FS_NOT_FOUND:   return "no such file or directory";
    case FS_BAD_NAME:    return "bad file name";
    case FS_DISK_FULL:   return "disk full";
    case FS_DIR_FULL:    return "directory full";
    case FS_IO_ERROR:    return "disk I/O error";
    case FS_TOO_BIG:     return "file too big";
    case FS_NO_MEMORY:   return "out of memory";
    case FS_NOT_DIR:     return "not a directory";
    case FS_IS_DIR:      return "is a directory";
    case FS_NOT_EMPTY:   return "directory not empty";
    case FS_EXISTS:      return "already exists";
    }
    return "unknown error";
}
