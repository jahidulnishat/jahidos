/* commands.h - the table of shell commands */
#ifndef SHELL_COMMANDS_H
#define SHELL_COMMANDS_H

struct command {
    const char *name;
    const char *args;                    /* shown in help, e.g. "<fg> <bg>" */
    const char *help;                    /* one-line description            */
    void (*run)(int argc, char **argv);  /* argv[0] is the command name     */
};

const struct command *command_find(const char *name);   /* NULL if unknown */
void commands_print_help(void);
void commands_print_usage(const char *name);   /* "help ls" */

#endif
