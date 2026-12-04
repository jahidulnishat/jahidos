/* guess.c - guess the number: a user program that reads the keyboard */
#include "user/ulib.h"

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    int secret = (int)(sys_uptime() * 7919u % 100) + 1;     /* "random" enough */
    char line[16];
    print("I am thinking of a number from 1 to 100. Ctrl+C gives up.\n");
    for (int tries = 1; ; tries++) {
        print("Your guess: ");
        if (readline(line, sizeof line) < 0) { print("Giving up? It was "); print_num(secret); print(".\n"); return 1; }
        int g = atoi(line);
        if (g < 1 || g > 100) { print("A number from 1 to 100, please.\n"); tries--; continue; }
        if (g < secret) print("Higher!\n");
        else if (g > secret) print("Lower!\n");
        else { print("Yes! You got it in "); print_num(tries); print(" tries.\n"); return 0; }
    }
}
