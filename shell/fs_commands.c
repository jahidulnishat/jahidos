/* fs_commands.c - shell commands for files on the FAT16 disk:
 * ls, cd, pwd, mkdir, cat, write, cp, rm, df. (The command table lives in commands.c.)
 *
 * The shell has a current directory; every name the user types goes
 * through path_resolve() first, so "../notes/a.txt" works anywhere. */
#include "shell/fs_commands.h"
#include "fs/fat.h"
#include "fs/path.h"
#include "drivers/ata.h"
#include "drivers/vga.h"
#include "mm/heap.h"
#include "lib/kprintf.h"
#include "lib/string.h"

#define CAT_MAX (64 * 1024)

static char cwd[FAT_PATH_MAX] = "/";

const char *fs_cwd(void) { return cwd; }

static int need_fs(void) {
    if (fat_mounted()) return 1;
    kprintf("No filesystem: start QEMU with a disk (make run does this).\n");
    return 0;
}

static void error(const char *what, const char *name, int err) {
    kprintf("%s %s: %s\n", what, name, fat_strerror(err));
}

/* The name the user typed -> an absolute path. 0 if it is too long. */
static int full_path(const char *name, char out[FAT_PATH_MAX]) {
    if (path_resolve(cwd, name, out, FAT_PATH_MAX) == 0) return 1;
    kprintf("%s: path too long\n", name);
    return 0;
}

struct ls_totals { uint32_t files, dirs, bytes; };

static void ls_one(const struct fat_file *f, void *ctx) {
    struct ls_totals *t = ctx;
    if (f->is_dir) kprintf("     <DIR>");
    else           kprintf(" %9u", f->size);
    kprintf("  %u-%02u-%02u %02u:%02u  ", f->year, f->month, f->day, f->hour, f->minute);
    vga_set_fg(f->is_dir ? LIGHT_BLUE : YELLOW);
    kprintf("%s%s\n", f->name, f->is_dir ? "/" : "");
    vga_set_fg(LIGHT_GREY);
    if (f->is_dir) t->dirs++; else t->files++;
    t->bytes += f->size;
}

void cmd_ls(int argc, char **argv) {
    if (!need_fs()) return;
    char path[FAT_PATH_MAX];
    if (!full_path(argc > 1 ? argv[1] : ".", path)) return;
    struct ls_totals t = { 0, 0, 0 };
    kprintf("%s on volume %s:\n", path, fat_label());
    int err = fat_list(path, ls_one, &t);
    if (err < 0) { error("ls", path, err); return; }
    uint32_t total, free;
    fat_usage(&total, &free);
    kprintf("  %u files, %u dirs, %u bytes. %u KB free.\n", t.files, t.dirs, t.bytes, free / 1024);
}

void cmd_cd(int argc, char **argv) {
    if (!need_fs()) return;
    char path[FAT_PATH_MAX];
    if (!full_path(argc > 1 ? argv[1] : "/", path)) return;
    struct fat_file info;
    int err = fat_stat(path, &info);
    if (err < 0) { error("cd", path, err); return; }
    if (!info.is_dir) { error("cd", path, FS_NOT_DIR); return; }
    memcpy(cwd, path, strlen(path) + 1);
}

void cmd_pwd(int argc, char **argv) {
    (void)argc; (void)argv;
    kprintf("%s\n", cwd);
}

void cmd_mkdir(int argc, char **argv) {
    if (argc != 2) { kprintf("Usage: mkdir <directory>\n"); return; }
    if (!need_fs()) return;
    char path[FAT_PATH_MAX];
    if (!full_path(argv[1], path)) return;
    int err = fat_mkdir(path);
    if (err < 0) error("mkdir", path, err);
}

void cmd_cat(int argc, char **argv) {
    if (argc != 2) { kprintf("Usage: cat <file>\n"); return; }
    if (!need_fs()) return;
    char path[FAT_PATH_MAX];
    if (!full_path(argv[1], path)) return;
    char *buf = kmalloc(CAT_MAX);
    if (!buf) { kprintf("cat: out of memory\n"); return; }
    int n = fat_read(path, buf, CAT_MAX);
    if (n < 0) error("cat", path, n);
    console_lock();                             /* the file in one piece */
    for (int i = 0; i < n; i++) {               /* binary bytes are shown as '.' */
        char c = buf[i];
        vga_putc((c >= ' ' && c < 127) || c == '\n' || c == '\t' ? c : '.');
    }
    if (n > 0 && buf[n - 1] != '\n') vga_putc('\n');
    console_unlock();
    kfree(buf);
}

/* "write <file> <text...>": the shell splits at spaces; quote a name with
 * spaces: write "my notes.txt" hello */
void cmd_write(int argc, char **argv) {
    if (argc < 3) { kprintf("Usage: write <file> <text...>   (creates or replaces the file)\n"); return; }
    if (!need_fs()) return;
    char path[FAT_PATH_MAX];
    if (!full_path(argv[1], path)) return;
    char text[256];
    const int max = sizeof text - 1;               /* keep room for the final '\n' */
    int len = 0;
    for (int i = 2; i < argc; i++) {               /* join the words with spaces */
        if (i > 2 && len < max) text[len++] = ' ';
        for (const char *s = argv[i]; *s && len < max; s++) text[len++] = *s;
    }
    text[len++] = '\n';
    int err = fat_write(path, text, (uint32_t)len);
    if (err < 0) error("write", path, err);
    else kprintf("Wrote %d bytes to %s.\n", len, path);
}

void cmd_cp(int argc, char **argv) {
    if (argc != 3) { kprintf("Usage: cp <from> <to>   (<to> may be a directory)\n"); return; }
    if (!need_fs()) return;
    char from[FAT_PATH_MAX], to[FAT_PATH_MAX];
    if (!full_path(argv[1], from) || !full_path(argv[2], to)) return;
    struct fat_file info;
    int err = fat_stat(from, &info);
    if (err < 0) { error("cp", from, err); return; }
    if (info.is_dir) { error("cp", from, FS_IS_DIR); return; }
    struct fat_file dest;                          /* into a directory: keep the name */
    if (fat_stat(to, &dest) == FS_OK && dest.is_dir) {
        char joined[FAT_PATH_MAX];
        if (path_resolve(to, path_basename(from), joined, FAT_PATH_MAX) < 0) { error("cp", to, FS_BAD_NAME); return; }
        memcpy(to, joined, FAT_PATH_MAX);
    }
    uint8_t *buf = kmalloc(info.size ? info.size : 1);
    if (!buf) { kprintf("cp: out of memory\n"); return; }
    int n = fat_read(from, buf, info.size);
    if (n < 0) error("cp", from, n);
    else if ((err = fat_write(to, buf, (uint32_t)n)) < 0) error("cp", to, err);
    else kprintf("Copied %d bytes: %s -> %s\n", n, from, to);
    kfree(buf);
}

void cmd_rm(int argc, char **argv) {
    if (argc != 2) { kprintf("Usage: rm <file or empty directory>\n"); return; }
    if (!need_fs()) return;
    char path[FAT_PATH_MAX];
    if (!full_path(argv[1], path)) return;
    if (strncmp(cwd, path, strlen(path)) == 0 && (cwd[strlen(path)] == '/' || cwd[strlen(path)] == '\0')) {
        kprintf("rm: %s is the current directory (or holds it)\n", path);
        return;
    }
    int err = fat_delete(path);
    if (err < 0) error("rm", path, err);
    else kprintf("Deleted %s.\n", path);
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
