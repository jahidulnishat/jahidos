/* commands.c - every shell command, and the table that lists them.
 * To add a command: write a cmd_xxx() function and add one line to `commands`.
 */
#include "shell/commands.h"
#include "shell/shell.h"
#include "drivers/vga.h"
#include "drivers/timer.h"
#include "arch/reboot.h"
#include "kernel/sysinfo.h"
#include "kernel/version.h"
#include "lib/kprintf.h"
#include "lib/string.h"

/* ---------------- the commands ---------------- */

static void cmd_help(int argc, char **argv) {
    (void)argc; (void)argv;
    commands_print_help();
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
    (void)argc; (void)argv;
    kprintf("Lower memory: %u KB\n", sysinfo.mem_lower_kb);
    kprintf("Upper memory: %u KB (%u MB)\n", sysinfo.mem_upper_kb, sysinfo.mem_upper_kb / 1024);
    kprintf("Total:        %u MB\n", (sysinfo.mem_lower_kb + sysinfo.mem_upper_kb) / 1024);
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

static void cmd_panic(int argc, char **argv) {
    if (argc > 1 && strcmp(argv[1], "ud2") == 0) {
        kprintf("Executing an invalid instruction...\n");
        __asm__ volatile ("ud2");
    }
    kprintf("Dividing by zero... (try 'panic ud2' for an invalid opcode)\n");
    volatile int a = 1, b = 0;
    volatile int c = a / b;
    (void)c;
}

static void cmd_reboot(int argc, char **argv) {
    (void)argc; (void)argv;
    kprintf("Rebooting...\n");
    timer_sleep_ms(300);                 /* let the user see the message */
    reboot();
}

/* ---------------- the table ---------------- */

static const struct command commands[] = {
    { "help",   "",          "show this list",                       cmd_help   },
    { "clear",  "",          "clear the screen",                     cmd_clear  },
    { "echo",   "<text>",    "print the text back",                  cmd_echo   },
    { "uptime", "",          "time since boot",                      cmd_uptime },
    { "color",  "<fg> <bg>", "change text colors (no args: list)",   cmd_color  },
    { "mem",    "",          "show memory information",              cmd_mem    },
    { "about",  "",          "about JahidOS",                        cmd_about  },
    { "panic",  "[ud2]",     "crash on purpose (test the panic screen)", cmd_panic },
    { "reboot", "",          "restart the computer",                 cmd_reboot },
};
#define COMMAND_COUNT (int)(sizeof commands / sizeof commands[0])

const struct command *command_find(const char *name) {
    for (int i = 0; i < COMMAND_COUNT; i++)
        if (strcmp(commands[i].name, name) == 0) return &commands[i];
    return 0;
}

void commands_print_help(void) {
    kprintf("Available commands:\n");
    for (int i = 0; i < COMMAND_COUNT; i++) {
        vga_set_fg(YELLOW);
        kprintf("  %-8s", commands[i].name);
        vga_set_fg(DARK_GREY);
        kprintf("%-11s", commands[i].args);
        vga_set_color_raw(shell_text_color());
        kprintf("%s\n", commands[i].help);
    }
}
