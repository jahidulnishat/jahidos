/* logo.c - the big JahidOS letters */
#include "kernel/logo.h"
#include "drivers/vga.h"
#include "lib/kprintf.h"

void logo_print(void) {
    vga_set_fg(LIGHT_CYAN);
    kprintf("     _       _     _     _  ___  ____  \n");
    kprintf("    | | __ _| |__ (_) __| |/ _ \\/ ___| \n");
    kprintf(" _  | |/ _` | '_ \\| |/ _` | | | \\___ \\ \n");
    kprintf("| |_| | (_| | | | | | (_| | |_| |___) |\n");
    kprintf(" \\___/ \\__,_|_| |_|_|\\__,_|\\___/|____/ \n\n");
}
