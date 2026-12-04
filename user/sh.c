/* sh.c - a shell that runs in USER MODE (ring 3).
 *
 * Unlike the kernel's built-in shell, this one is an ordinary program:
 * it reads the keyboard with read(STDIN), and runs every command as a
 * separate program from /bin with spawn() + wait(). Only cd, pwd, exit
 * and help are built in (a child cannot change its parent's directory).
 *
 *   sh:/notes$ ls
 *   sh:/notes$ cat "my notes.txt"
 *   sh:/notes$ count &           (runs in the background)
 * Ctrl+C stops the running program, or clears the line at the prompt.
 */
#include "user/ulib.h"

#define LINE_MAX 160

/* Split off the first word: "cat a b" -> "cat", rest = "a b" */
static char *first_word(char *line, char **rest) {
    while (*line == ' ') line++;
    char *word = line;
    while (*line && *line != ' ') line++;
    if (*line) *line++ = '\0';
    while (*line == ' ') line++;
    *rest = line;
    return word;
}

static void help(void) {
    print("Built in:  cd [dir]  pwd  exit [code]  help\n");
    print("Programs in /bin (anything else you type runs /bin/<name>.elf):\n ");
    struct dirinfo d;
    for (uint32_t i = 0; sys_readdir("/bin", i, &d) == 1; i++) {
        int n = (int)strlen(d.name);
        if (n > 4 && strcmp(d.name + n - 4, ".elf") == 0) {
            d.name[n - 4] = '\0';
            print(" "); print(d.name);
        }
    }
    print("\nAdd & to run in the background. Ctrl+C stops a program.\n");
}

static void run(char *cmd, char *args) {
    int background = 0;
    int n = (int)strlen(args);
    if (n > 0 && args[n - 1] == '&') {           /* "count &" */
        background = 1;
        args[--n] = '\0';
        while (n > 0 && args[n - 1] == ' ') args[--n] = '\0';
    }
    int32_t pid = sys_spawn(cmd, args, background ? SPAWN_BACKGROUND : 0);
    if (pid < 0) {
        print("sh: "); print(cmd); print(": ");
        print(pid == ENOENT ? "command not found" : strerror(pid)); print("\n");
        return;
    }
    if (background) { print("["); print_num(pid); print("] started\n"); return; }
    int32_t code = sys_wait(pid);
    if (code == EXIT_KILLED)       print("^C\n");
    else if (code == EXIT_CRASHED) { print("sh: "); print(cmd); print(" crashed\n"); }
    else if (code != 0)            { print("["); print(cmd); print(" exited with code "); print_num(code); print("]\n"); }
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    char line[LINE_MAX], cwd[128];
    print("JahidOS user shell (ring 3, pid "); print_num(sys_getpid());
    print("). Type help, or exit to go back.\n");

    for (;;) {
        sys_getcwd(cwd, sizeof cwd);
        print("sh:"); print(cwd); print("$ ");
        if (readline(line, sizeof line) < 0) continue;       /* Ctrl+C: new prompt */

        char *args;
        char *cmd = first_word(line, &args);
        if (!*cmd) continue;
        if (strcmp(cmd, "exit") == 0) return *args ? atoi(args) : 0;
        else if (strcmp(cmd, "help") == 0) help();
        else if (strcmp(cmd, "pwd") == 0) { print(cwd); print("\n"); }
        else if (strcmp(cmd, "cd") == 0) {
            char *dir = *args ? args : "/";
            int n = (int)strlen(dir);                         /* cd "my dir" */
            if (dir[0] == '"' && n > 1 && dir[n - 1] == '"') { dir[n - 1] = '\0'; dir++; }
            int32_t r = sys_chdir(dir);
            if (r < 0) { print("cd: "); print(dir); print(": "); print(strerror(r)); print("\n"); }
        }
        else run(cmd, args);
    }
}
