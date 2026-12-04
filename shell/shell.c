/* shell.c - read a line, split it into words, run the command.
 *
 * Line editing: printable keys are added, Backspace deletes the last
 * character (never the prompt), Enter runs the line, Up/Down walk
 * through the last few commands (history).
 */
#include "shell/shell.h"
#include "shell/fs_commands.h"
#include "shell/commands.h"
#include "drivers/keyboard.h"
#include "drivers/vga.h"
#include "lib/kprintf.h"
#include "lib/string.h"

#define HISTORY_SIZE 8

static uint8_t text_color = VGA_COLOR(LIGHT_GREY, BLACK);
static char history[HISTORY_SIZE][SHELL_MAX_LINE];
static int  history_count;               /* how many lines have been saved in total */

uint8_t shell_text_color(void)             { return text_color; }
void    shell_set_text_color(uint8_t color) { text_color = color; }

static void prompt(void) {
    vga_set_color_raw(text_color);
    int bg = text_color >> 4;           /* green prompt, unless the background is green */
    vga_set_fg(bg == GREEN || bg == LIGHT_GREEN ? WHITE : LIGHT_GREEN);
    kprintf("jahidos:%s> ", fs_cwd());
    vga_set_color_raw(text_color);
}

/* Erase what the user typed so far and show `text` instead */
static int replace_line(char *line, int len, const char *text) {
    while (len--) vga_putc('\b');
    len = 0;
    while (text[len] && len < SHELL_MAX_LINE - 1) { line[len] = text[len]; vga_putc(text[len]); len++; }
    line[len] = '\0';
    return len;
}

/* Read one line from the keyboard into `line` (with echo and editing) */
static void read_line(char *line) {
    int len = 0;
    int hist = history_count;            /* history position; == count means "new line" */
    line[0] = '\0';

    for (;;) {
        int c = kbd_getchar();
        if (c == '\n') { vga_putc('\n'); line[len] = '\0'; return; }
        if (c == KEY_CTRL_C) { kprintf("^C\n"); line[0] = '\0'; return; }   /* cancel the line */
        if (c == '\b') {
            if (len > 0) { len--; line[len] = '\0'; vga_putc('\b'); }
        } else if (c == KEY_UP || c == KEY_DOWN) {
            int oldest = history_count > HISTORY_SIZE ? history_count - HISTORY_SIZE : 0;
            if (c == KEY_UP && hist > oldest) hist--;
            else if (c == KEY_DOWN && hist < history_count) hist++;
            else continue;
            line[len] = '\0';
            len = replace_line(line, len, hist < history_count ? history[hist % HISTORY_SIZE] : "");
        } else if (c >= ' ' && c < 127 && len < SHELL_MAX_LINE - 1) {
            line[len++] = (char)c;
            vga_putc((char)c);
        }
    }
}

/* Split "color 2 0" into argv = {"color", "2", "0"}. Changes `line` in place.
 * Double quotes keep spaces in one word: cat "my notes.txt" */
static int parse(char *line, char **argv) {
    int argc = 0;
    while (*line && argc < SHELL_MAX_ARGS) {
        while (*line == ' ') *line++ = '\0';           /* skip spaces */
        if (!*line) break;
        if (*line == '"') {                            /* a quoted word */
            argv[argc++] = ++line;
            while (*line && *line != '"') line++;
            if (*line) *line++ = '\0';
            continue;
        }
        argv[argc++] = line;
        while (*line && *line != ' ') line++;          /* skip the word */
    }
    return argc;
}

static void remember(const char *line) {
    if (history_count && strcmp(history[(history_count - 1) % HISTORY_SIZE], line) == 0) return;
    char *slot = history[history_count % HISTORY_SIZE];
    memcpy(slot, line, strlen(line) + 1);
    history_count++;
}

void shell_run(void) {
    static char line[SHELL_MAX_LINE];
    char *argv[SHELL_MAX_ARGS];

    vga_set_color_raw(text_color);
    kprintf("\nWelcome to the JahidOS shell. Type ");
    vga_set_fg(YELLOW); kprintf("help");
    vga_set_color_raw(text_color); kprintf(" to see what I can do.\n\n");

    for (;;) {
        prompt();
        read_line(line);
        if (line[0]) remember(line);

        int argc = parse(line, argv);
        if (argc == 0) continue;

        const struct command *cmd = command_find(argv[0]);
        if (cmd) {
            cmd->run(argc, argv);
        } else {
            vga_set_fg(LIGHT_RED);
            kprintf("Unknown command '%s'. Type 'help' to see all commands.\n", argv[0]);
        }
        vga_set_color_raw(text_color);
    }
}
