/* shell.h - the interactive command line */
#ifndef SHELL_SHELL_H
#define SHELL_SHELL_H
#include <stdint.h>

#define SHELL_MAX_LINE 256
#define SHELL_MAX_ARGS 16

void    shell_run(void) __attribute__((noreturn));   /* never returns */
uint8_t shell_text_color(void);                      /* color chosen with `color` */
void    shell_set_text_color(uint8_t color);

#endif
