/* commands.c - every shell command, and the table that lists them.
 * To add a command: write a cmd_xxx() function and add one line to `commands`.
 */
#include "shell/commands.h"
#include "shell/shell.h"
#include "drivers/vga.h"
#include "drivers/timer.h"
#include "arch/reboot.h"
#include "mm/pmm.h"
#include "mm/heap.h"
#include "apps/snake.h"
#include "drivers/rtc.h"
#include "arch/paging.h"
#include "kernel/task.h"
#include "apps/demos.h"
#include "kernel/process.h"
#include "shell/fs_commands.h"
#include "apps/synctest.h"
#include "apps/gfxdemo.h"
#include "apps/smpdemo.h"
#include "kernel/logo.h"
#include "shell/net_commands.h"
#include "drivers/pci.h"
#include "kernel/version.h"
#include "lib/kprintf.h"
#include "lib/string.h"

/* ---------------- the commands ---------------- */

static void cmd_help(int argc, char **argv) {
    if (argc > 1) commands_print_usage(argv[1]);
    else commands_print_help();
}

static void cmd_clear(int argc, char **argv) {
    (void)argc; (void)argv;
    vga_clear();
}

static void cmd_echo(int argc, char **argv) {
    for (int i = 1; i < argc; i++) kprintf(i > 1 ? " %s" : "%s", argv[i]);
    kprintf("\n");
}

static void cmd_uptime(int argc, char **argv) {
    (void)argc; (void)argv;
    uint32_t s = timer_uptime_seconds();
    kprintf("Up %u h %u min %u s  (%u timer ticks at %u Hz)\n",
            s / 3600, (s / 60) % 60, s % 60, timer_ticks(), TIMER_HZ);
}

static const char *color_names[16] = {
    "black", "blue", "green", "cyan", "red", "magenta", "brown", "grey",
    "darkgrey", "lightblue", "lightgreen", "lightcyan", "lightred", "pink", "yellow", "white"
};

/* "green" -> 2, "14" -> 14, anything else -> -1 */
static int parse_color(const char *s) {
    for (int i = 0; i < 16; i++) if (strcmp(s, color_names[i]) == 0) return i;
    if (*s < '0' || *s > '9') return -1;
    int n = atoi(s);
    return n <= 15 ? n : -1;
}

static void cmd_color(int argc, char **argv) {
    int fg = argc == 3 ? parse_color(argv[1]) : -1;
    int bg = argc == 3 ? parse_color(argv[2]) : -1;
    if (fg < 0 || bg < 0) {
        kprintf("Usage: color <fg> <bg>   (a number 0-15 or a name)\n");
        for (int i = 0; i < 16; i++) {
            vga_set_color(i, i == BLACK ? LIGHT_GREY : BLACK);
            kprintf("%2d %-11s", i, color_names[i]);
            if (i % 4 == 3) kprintf("\n");
        }
        vga_set_color_raw(shell_text_color());
        return;
    }
    if (fg == bg) { kprintf("Text and background are the same color - you would see nothing!\n"); return; }
    shell_set_text_color(VGA_COLOR(fg, bg));
    vga_set_color_raw(shell_text_color());
    vga_clear();
    kprintf("Color set to %s on %s.\n", color_names[fg], color_names[bg]);
}

static void cmd_mem(int argc, char **argv) {
    if (argc > 1 && strcmp(argv[1], "map") == 0) { pmm_print_map(); return; }

    uint32_t total = pmm_total_frames(), used = pmm_used_frames(), free = total - used;
    kprintf("Physical memory (4 KB frames):\n");
    kprintf("  Total: %6u KB  (%u MB, %u frames)\n", total * 4, total * 4 / 1024, total);
    kprintf("  Used:  %6u KB  (%u frames: low 1 MB, kernel, heap)\n", used * 4, used);
    kprintf("  Free:  %6u KB  (%u MB, %u frames)\n", free * 4, free * 4 / 1024, free);

    struct heap_stats h;
    heap_get_stats(&h);
    kprintf("Kernel heap:\n");
    kprintf("  Size:  %6u KB, in use: %u bytes in %u blocks, %u free blocks\n",
            h.size / 1024, h.used, h.blocks_used, h.blocks_free);
    kprintf("Paging: kernel at 0xC0000000 + RAM (%u MB, %u tables); user space 4 MB - 3 GB\n",
            paging_mapped_bytes() / (1024 * 1024), paging_tables());
    kprintf("Type 'mem map' for the BIOS memory map.\n");
}

/* Pass/fail line for memtest */
static int check(const char *what, int good) {
    vga_set_fg(good ? LIGHT_GREEN : LIGHT_RED);
    kprintf(good ? "  [pass] " : "  [FAIL] ");
    vga_set_color_raw(shell_text_color());
    kprintf("%s\n", what);
    return good;
}

static void cmd_memtest(int argc, char **argv) {
    (void)argc; (void)argv;
    int ok = 1;
    struct heap_stats before, after;
    heap_get_stats(&before);
    uint32_t frames_before = pmm_used_frames();

    /* 1. Page frames: allocate a few, check they differ and are aligned, free them */
    uint32_t f[4];
    for (int i = 0; i < 4; i++) f[i] = pmm_alloc_frame();
    int distinct = f[0] && f[1] != f[0] && f[2] != f[1] && f[3] != f[2];
    int aligned  = !((f[0] | f[1] | f[2] | f[3]) & (PAGE_SIZE - 1));
    kprintf("  frames: 0x%08X 0x%08X 0x%08X 0x%08X\n", f[0], f[1], f[2], f[3]);
    ok &= check("4 page frames allocated, distinct and 4 KB aligned", distinct && aligned);
    for (int i = 0; i < 4; i++) pmm_free_frame(f[i]);
    ok &= check("frames freed, counter back to start", pmm_used_frames() == frames_before);

    /* 2. Heap: blocks of different sizes, fill each with a pattern, verify */
    static const uint32_t sizes[] = { 1, 16, 100, 1000, 4096, 20000, 64 * 1024 };
    uint8_t *p[7];
    int all = 1, intact = 1;
    for (int i = 0; i < 7; i++) {
        p[i] = kmalloc(sizes[i]);
        if (!p[i] || ((uint32_t)p[i] & 15)) all = 0;
        else memset(p[i], 0x40 + i, sizes[i]);
    }
    ok &= check("7 blocks from 1 byte to 64 KB, 16-byte aligned", all);
    for (int i = 0; all && i < 7; i++)
        for (uint32_t j = 0; j < sizes[i]; j++) if (p[i][j] != 0x40 + i) intact = 0;
    ok &= check("no block overwrote another", all && intact);

    /* 3. Free every other block, then the rest: everything should merge back */
    for (int i = 0; i < 7; i += 2) kfree(p[i]);
    for (int i = 1; i < 7; i += 2) kfree(p[i]);
    heap_get_stats(&after);
    ok &= check("all blocks freed and merged again", after.used == before.used);

    /* 4. Reuse: freeing then asking again gives the same memory back */
    void *a = kmalloc(256); kfree(a);
    void *b = kmalloc(256); kfree(b);
    ok &= check("freed memory is reused", a == b);

    /* 5. A block bigger than the heap makes it grow */
    void *big = kmalloc(before.size + 1);
    ok &= check("huge block makes the heap grow", big != 0);
    kfree(big);

    vga_set_fg(ok ? LIGHT_GREEN : LIGHT_RED);
    kprintf(ok ? "memtest: all tests passed\n" : "memtest: SOME TESTS FAILED\n");
}

static void cmd_about(int argc, char **argv) {
    (void)argc; (void)argv;
    vga_set_fg(LIGHT_CYAN);
    kprintf("JahidOS v%s\n", JAHIDOS_VERSION);
    vga_set_color_raw(shell_text_color());
    kprintf("A hobby 32-bit x86 operating system written in C.\n");
    kprintf("Made by Md Jahidul Kamal Islam (github.com/jahidulnishat).\n");
    kprintf("Boots with GRUB (Multiboot), runs in protected mode, no libc.\n");
}

static void cmd_logo(int argc, char **argv) {
    (void)argc; (void)argv;
    logo_print();
    vga_set_fg(YELLOW);
    kprintf("JahidOS v%s - made by Md Jahidul Kamal Islam\n", JAHIDOS_VERSION);
}

static void cmd_time(int argc, char **argv) {
    (void)argc; (void)argv;
    static const char *months[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                      "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    struct rtc_time t, u;
    rtc_read_local(&t);
    rtc_read(&u);
    if (t.month < 1 || t.month > 12) { kprintf("The RTC returned a strange date.\n"); return; }
    kprintf("%s, %u %s %u  %02u:%02u:%02u  (%s)\n", rtc_weekday(&t), t.day, months[t.month - 1],
            t.year, t.hour, t.minute, t.second, TIMEZONE_NAME);
    kprintf("%s, %u %s %u  %02u:%02u:%02u  (UTC, the hardware clock)\n", rtc_weekday(&u), u.day,
            months[u.month - 1], u.year, u.hour, u.minute, u.second);
}

static void cmd_panic(int argc, char **argv) {
    if (argc > 1 && strcmp(argv[1], "pf") == 0) {
        kprintf("Reading from a NULL pointer (page 0 is not mapped)...\n");
        volatile uintptr_t null_addr = 0;       /* volatile: the compiler can't see it is NULL */
        volatile uint32_t v = *(volatile uint32_t *)null_addr;
        (void)v;
    }
    if (argc > 1 && strcmp(argv[1], "ud2") == 0) {
        kprintf("Executing an invalid instruction...\n");
        __asm__ volatile ("ud2");
    }
    kprintf("Dividing by zero... (also try 'panic ud2' or 'panic pf')\n");
    volatile int a = 1, b = 0;
    volatile int c = a / b;
    (void)c;
}

static void cmd_snake(int argc, char **argv) {
    (void)argc; (void)argv;
    snake_run();
    vga_set_color_raw(shell_text_color());
    vga_clear();
    kprintf("Thanks for playing Snake!\n");
}

static void cmd_ps(int argc, char **argv) {
    (void)argc; (void)argv;
    uint32_t total = 0;
    for (int i = 0; i < MAX_TASKS; i++) total += task_get(i)->cpu_ticks;
    kprintf("  ID  NAME          RING STATE      CPU TICKS   CPU%%   MEMORY\n");
    for (int i = 0; i < MAX_TASKS; i++) {
        const struct task *t = task_get(i);
        if (t->state == TASK_UNUSED) continue;
        kprintf("  %-3d %-13s %-4u %-10s %9u   %3u%%", t->id, t->name, t->ring, task_state_name(t->state),
                t->cpu_ticks, total ? t->cpu_ticks * 100 / total : 0);
        int kb = process_memory_kb(t->id);
        if (kb >= 0) kprintf("  %5d KB\n", kb); else kprintf("        -\n");
    }
}

static void cmd_spawn(int argc, char **argv) {
    if (argc != 2) { kprintf("Usage: spawn <%s>\n", demo_names()); return; }
    int id = demo_spawn(argv[1]);
    if (id == -1)      kprintf("No demo called '%s'. Try: %s\n", argv[1], demo_names());
    else if (id == -2) kprintf("No room: at most 4 demo tasks at once (use 'kill <id>').\n");
    else               kprintf("Started task %d (%s). Watch the status bar; 'ps' lists tasks.\n", id, argv[1]);
}

static void cmd_kill(int argc, char **argv) {
    if (argc != 2 || argv[1][0] < '0' || argv[1][0] > '9') { kprintf("Usage: kill <id>  (see 'ps')\n"); return; }
    int id = atoi(argv[1]);
    if (task_kill(id) == 0) kprintf("Task %d killed.\n", id);
    else kprintf("Cannot kill task %d (no such task, or it is the shell / idle).\n", id);
}

static void cmd_run(int argc, char **argv) {
    if (argc < 2) { kprintf("Usage: run <program> [args...] [&]\n"); process_list(); return; }
    int background = strcmp(argv[argc - 1], "&") == 0;
    if (background) argc--;
    char args[128];                              /* the arguments, quoted again if needed */
    int len = 0;
    for (int i = 2; i < argc; i++) {
        int quote = 0;
        for (const char *c = argv[i]; *c; c++) if (*c == ' ') quote = 1;
        len += ksnprintf(args + len, sizeof args - (uint32_t)len, quote ? "%s\"%s\"" : "%s%s",
                         i > 2 ? " " : "", argv[i]);
        if (len >= (int)sizeof args - 1) { kprintf("run: arguments too long\n"); return; }
    }
    args[len] = '\0';
    int id = process_spawn(argv[1], args, fs_cwd(), background);
    if (id == -1) { kprintf("Cannot run '%s': %s.\n", argv[1], process_last_error()); return; }
    if (id == -3) { kprintf("Cannot load '%s': %s.\n", argv[1], process_last_error()); return; }
    if (id < 0)   { kprintf("Cannot start '%s': no free process slot or memory.\n", argv[1]); return; }
    if (background) { kprintf("[%d] %s started in the background\n", id, argv[1]); return; }
    int code = process_wait(id);
    vga_set_fg(DARK_GREY);
    if (code == EXIT_CRASHED)     kprintf("[%s crashed; the kernel is fine]\n", argv[1]);
    else if (code == EXIT_KILLED) kprintf("\n[%s stopped with Ctrl+C]\n", argv[1]);
    else                          kprintf("[%s exited with code %d]\n", argv[1], code);
}

static void cmd_gfx(int argc, char **argv) {
    (void)argc; (void)argv;
    gfxdemo_run();
}

static void cmd_smp(int argc, char **argv) { smpdemo_run(argc, argv); }

static void cmd_lspci(int argc, char **argv) {
    (void)argc; (void)argv;
    pci_list();
}

static void cmd_synctest(int argc, char **argv) {
    (void)argc; (void)argv;
    synctest_run();
}

static void cmd_reboot(int argc, char **argv) {
    (void)argc; (void)argv;
    kprintf("Rebooting...\n");
    timer_sleep_ms(300);                 /* let the user see the message */
    reboot();
}

/* ---------------- the table ---------------- */

static const struct command commands[] = {
    { "help",    "[command]",     "this list, or help on one", cmd_help    },
    { "clear",   "",              "clear the screen",                     cmd_clear   },
    { "echo",    "<text>",        "print the text back",                  cmd_echo    },
    { "uptime",  "",              "time since boot",                      cmd_uptime  },
    { "time",    "",              "date and time (Bangladesh)",    cmd_time    },
    { "color",   "<fg> <bg>",     "text colors (no args: list)",   cmd_color   },
    { "about",   "",              "about JahidOS",                        cmd_about   },
    { "logo",    "",              "show the big JahidOS logo",            cmd_logo    },
    { "mem",     "[map]",         "memory: total / used / free",          cmd_mem     },
    { "memtest", "",              "test page frames and kmalloc",  cmd_memtest },
    { "ls",      "[dir]",         "list a directory",                     cmd_ls      },
    { "cd",      "[dir]",         "change directory (no arg: /)",        cmd_cd      },
    { "pwd",     "",              "show the current directory",           cmd_pwd     },
    { "mkdir",   "<dir>",         "make a directory",                     cmd_mkdir   },
    { "cat",     "<file>",        "show a file",                          cmd_cat     },
    { "write",   "<file> <text>", "write text into a file", cmd_write },
    { "cp",      "<from> <to>",   "copy a file (into a dir too)", cmd_cp     },
    { "rm",      "<path>",        "delete a file or empty dir",  cmd_rm      },
    { "df",      "",              "disk and filesystem usage",            cmd_df      },
    { "run",     "<prog> [&]",    "run a program [args] [&]", cmd_run },
    { "ps",      "",              "list running tasks",                   cmd_ps      },
    { "spawn",   "<demo>",        "start a status bar demo", cmd_spawn },
    { "kill",    "<id>",          "stop a task",                          cmd_kill    },
    { "synctest","",              "mutex and semaphore demo", cmd_synctest },
    { "snake",   "",              "play Snake (arrows/WASD)",  cmd_snake   },
    { "gfx",     "",              "graphics mode demo (800x600)", cmd_gfx     },
    { "ifconfig","[ip mask gw]",  "network settings",           cmd_ifconfig },
    { "dhcp",    "",              "get an address by DHCP",     cmd_dhcp    },
    { "ping",    "<host> [count]","ping a computer",            cmd_ping    },
    { "host",    "<name>",        "DNS lookup: name -> address", cmd_host   },
    { "arp",     "",              "the ARP cache (IP -> MAC)",  cmd_arp     },
    { "lspci",   "",              "list the PCI devices",       cmd_lspci   },
    { "smp",     "[limit]",       "CPUs + parallel prime count", cmd_smp     },
    { "panic",   "[ud2|pf]",      "crash on purpose (panic)", cmd_panic },
    { "reboot",  "",              "restart the computer",                 cmd_reboot  },
};
#define COMMAND_COUNT (int)(sizeof commands / sizeof commands[0])

const struct command *command_find(const char *name) {
    for (int i = 0; i < COMMAND_COUNT; i++)
        if (strcmp(commands[i].name, name) == 0) return &commands[i];
    return 0;
}

/* All commands in two columns (name + what it does, shortened to fit) */
void commands_print_help(void) {
    for (int i = 0; i < COMMAND_COUNT; i++) {
        vga_set_fg(YELLOW);
        kprintf("  %-9s", commands[i].name);
        vga_set_color_raw(shell_text_color());
        char text[29];
        int n = 0;
        while (commands[i].help[n] && n < 28) { text[n] = commands[i].help[n]; n++; }
        if (commands[i].help[n]) text[n - 1] = '~';      /* cut: show that something is missing */
        text[n] = '\0';
        kprintf(i % 2 == 0 ? "%-29s" : "%s\n", text);
    }
    if (COMMAND_COUNT % 2) kprintf("\n");
    kprintf("'help <command>' shows how to use one.\n");
}

void commands_print_usage(const char *name) {
    const struct command *c = command_find(name);
    if (!c) { kprintf("No command '%s'.\n", name); return; }
    vga_set_fg(YELLOW);
    kprintf("%s %s\n", c->name, c->args);
    vga_set_color_raw(shell_text_color());
    kprintf("  %s\n", c->help);
}
