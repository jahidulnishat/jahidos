/* fs_commands.h - shell commands for files: ls cat write cp rm df */
#ifndef SHELL_FS_COMMANDS_H
#define SHELL_FS_COMMANDS_H

void cmd_ls(int argc, char **argv);
void cmd_cat(int argc, char **argv);
void cmd_write(int argc, char **argv);
void cmd_cp(int argc, char **argv);
void cmd_rm(int argc, char **argv);
void cmd_df(int argc, char **argv);

#endif
