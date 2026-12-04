/* fs_commands.h - shell commands for files: ls cd pwd mkdir cat write cp rm df */
#ifndef SHELL_FS_COMMANDS_H
#define SHELL_FS_COMMANDS_H

const char *fs_cwd(void);       /* the shell's current directory, "/" at boot */

void cmd_ls(int argc, char **argv);
void cmd_cd(int argc, char **argv);
void cmd_pwd(int argc, char **argv);
void cmd_mkdir(int argc, char **argv);
void cmd_cat(int argc, char **argv);
void cmd_write(int argc, char **argv);
void cmd_cp(int argc, char **argv);
void cmd_rm(int argc, char **argv);
void cmd_df(int argc, char **argv);

#endif
