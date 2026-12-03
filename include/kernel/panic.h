/* panic.h - the red screen of death */
#ifndef KERNEL_PANIC_H
#define KERNEL_PANIC_H
#include "arch/idt.h"

/* Fatal CPU exception: show its name and all registers, then halt */
void panic_exception(struct registers *r, const char *name) __attribute__((noreturn));

/* Fatal kernel error found by our own code (e.g. out of memory) */
void panic(const char *msg) __attribute__((noreturn));

#endif
