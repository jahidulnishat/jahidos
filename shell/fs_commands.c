/* fs_commands.c - shell commands for files on the FAT16 disk:
 * ls, cat, write, cp, rm, df. (The command table lives in commands.c.) */
#include "shell/fs_commands.h"
#include "fs/fat.h"
#include "drivers/ata.h"
#include "drivers/vga.h"
#include "mm/heap.h"
#include "lib/kprintf.h"
#include "lib/string.h"

#define CAT_MAX (64 * 1024)

static int need_fs(void) {
    if (fat_mounted()) return 1;
    kprintf("No filesystem: start QEMU with a disk (make run does this).\n");
    return 0;
}

static void error(const char *what, const char *name, int err) {
    kprintf("%s %s: %s\n", what, name, fat_strerror(err));
}

struct ls_totals { uint32_t files, bytes; };

static void ls_one(const struct fat_file *f, void *ctx) {
    struct ls_totals *t = ctx;
    vga_set_fg(f->is_dir ? LIGHT_BLUE : YELLOW);
    kprintf("  %-12s", f->name);
    vga_set_fg(LIGHT_GREY);
    if (f->is_dir) kprintf("     <DIR>");
    else           kprintf(" %9u", f->size);
    kprintf("  %u-%02u-%02u %02u:%02u\n", f->year, f->month, f->day, f->hour, f->minute);
    t->files++;
    t->bytes += f->size;
}

void cmd_ls(int argc, char **argv) {
    (void)argc; (void)argv;
    if (!need_fs()) return;
    struct ls_totals t = { 0, 0 };
    kprintf("Volume %s:\n", fat_label());
    fat_list(ls_one, &t);
    uint32_t total, free;
    fat_usage(&total, &free);
    kprintf("  %u files, %u bytes. %u KB free.\n", t.files, t.bytes, free / 1024);
}

void cmd_cat(int argc, char **argv) {
    if (argc != 2) { kprintf("Usage: cat <file>\n"); return; }
    if (!need_fs()) return;
    char *buf = kmalloc(CAT_MAX);
    if (!buf) { kprintf("cat: out of memory\n"); return; }
    int n = fat_read(argv[1], buf, CAT_MAX);
    if (n < 0) error("cat", argv[1], n);
    for (int i = 0; i < n; i++) {               /* binary bytes are shown as '.' */
        char c = buf[i];
        vga_putc((c >= ' ' && c < 127) || c == '\n' || c == '\t' ? c : '.');
    }
    if (n > 0 && buf[n - 1] != '\n') vga_putc('\n');
    kfree(buf);
}

void cmd_write(int argc, char **argv) {
    if (argc < 3) { kprintf("Usage: write <file> <text...>   (creates or replaces the file)\n"); return; }
    if (!need_fs()) return;
    char text[256];
    const int max = sizeof text - 1;               /* keep room for the final '\n' */
    int len = 0;
    for (int i = 2; i < argc; i++) {               /* join the words with spaces */
        if (i > 2 && len < max) text[len++] = ' ';
        for (const char *s = argv[i]; *s && len < max; s++) text[len++] = *s;
    }
    text[len++] = '\n';
    int err = fat_write(argv[1], text, (uint32_t)len);
    if (err < 0) error("write", argv[1], err);
    else kprintf("Wrote %d bytes to %s.\n", len, argv[1]);
}

void cmd_cp(int argc, char **argv) {
    if (argc != 3) { kprintf("Usage: cp <from> <to>\n"); return; }
    if (!need_fs()) return;
    struct fat_file info;
    int err = fat_stat(argv[1], &info);
    if (err < 0) { error("cp", argv[1], err); return; }
    uint8_t *buf = kmalloc(info.size ? info.size : 1);
    if (!buf) { kprintf("cp: out of memory\n"); return; }
    int n = fat_read(argv[1], buf, info.size);
    if (n < 0) error("cp", argv[1], n);
    else if ((err = fat_write(argv[2], buf, (uint32_t)n)) < 0) error("cp", argv[2], err);
    else kprintf("Copied %d bytes: %s -> %s\n", n, argv[1], argv[2]);
    kfree(buf);
}

void cmd_rm(int argc, char **argv) {
    if (argc != 2) { kprintf("Usage: rm <file>\n"); return; }
    if (!need_fs()) return;
    int err = fat_delete(argv[1]);
    if (err < 0) error("rm", argv[1], err);
    else kprintf("Deleted %s.\n", argv[1]);
}

void cmd_df(int argc, char **argv) {
    (void)argc; (void)argv;
    if (!ata_present()) { kprintf("No hard disk.\n"); return; }
    kprintf("Disk:   %s, %u MB (%u sectors)\n", ata_model(), ata_sectors() / 2048, ata_sectors());
    if (!fat_mounted()) { kprintf("No FAT16 filesystem on it.\n"); return; }
    uint32_t total, free;
    fat_usage(&total, &free);
    kprintf("FAT16:  volume %s, %u KB total, %u KB used, %u KB free\n",
            fat_label(), total / 1024, (total - free) / 1024, free / 1024);
}
