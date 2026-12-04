/* demos.h - small demo tasks that show multitasking in the status bar */
#ifndef APPS_DEMOS_H
#define APPS_DEMOS_H

int         demo_spawn(const char *name);   /* task id, -1 = unknown name, -2 = no free slot */
const char *demo_names(void);               /* "spinner counter primes" */

#endif
