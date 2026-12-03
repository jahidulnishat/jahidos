/* kprintf.h - formatted printing: %d %i %u %x %X %s %c %p %%
 * Also supports a width and zero padding, e.g. %02u or %-8s. */
#ifndef LIB_KPRINTF_H
#define LIB_KPRINTF_H
#include <stdarg.h>
#include <stddef.h>

int kprintf(const char *fmt, ...);                           /* to the screen     */
int klog(const char *fmt, ...);                              /* to serial (COM1)  */
int ksnprintf(char *buf, size_t size, const char *fmt, ...); /* into a string     */

/* The engine behind all three: calls out(c, ctx) for every character */
typedef void (*putc_fn)(char c, void *ctx);
int kvformat(putc_fn out, void *ctx, const char *fmt, va_list ap);

#endif
