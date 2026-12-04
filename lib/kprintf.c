/* kprintf.c - a small printf for the kernel.
 * One formatting engine (kvformat) sends characters to a callback,
 * so the same code prints to the screen, the serial port or a buffer.
 */
#include <stdint.h>
#include "lib/kprintf.h"
#include "lib/string.h"
#include "drivers/vga.h"
#include "drivers/serial.h"
#include "kernel/sync.h"
#include "kernel/task.h"

/* Print s, padded to `width` with `pad` (on the left, or right if left_align) */
static int emit(putc_fn out, void *ctx, const char *s, int width, char pad, int left_align) {
    int len = (int)strlen(s), count = 0;
    /* zero padding goes after a minus sign: -0042 */
    if (pad == '0' && *s == '-' && !left_align) { out(*s++, ctx); count++; len--; width--; }
    if (!left_align) for (; width > len; width--) { out(pad, ctx); count++; }
    while (*s) { out(*s++, ctx); count++; }
    for (; width > len; width--) { out(' ', ctx); count++; }
    return count;
}

int kvformat(putc_fn out, void *ctx, const char *fmt, va_list ap) {
    int count = 0;
    char buf[34];

    for (; *fmt; fmt++) {
        if (*fmt != '%') { out(*fmt, ctx); count++; continue; }
        fmt++;

        int left_align = 0, width = 0;
        char pad = ' ';
        if (*fmt == '-') { left_align = 1; fmt++; }
        if (*fmt == '0') { pad = '0'; fmt++; }
        while (*fmt >= '0' && *fmt <= '9') width = width * 10 + (*fmt++ - '0');
        if (*fmt == 'l') fmt++;               /* %lu == %u on 32-bit */

        switch (*fmt) {
        case 'd': case 'i': itoa(va_arg(ap, int32_t), buf, 10); break;
        case 'u': {                            /* unsigned decimal */
            uint32_t v = va_arg(ap, uint32_t);
            int i = 33; buf[i] = '\0';
            do { buf[--i] = '0' + v % 10; v /= 10; } while (v);
            memcpy(buf, buf + i, 34 - i);
            break;
        }
        case 'x': itoa((int32_t)va_arg(ap, uint32_t), buf, 16); break;
        case 'X': {
            itoa((int32_t)va_arg(ap, uint32_t), buf, 16);
            for (char *p = buf; *p; p++) if (*p >= 'a') *p -= 32;
            break;
        }
        case 'p':                              /* pointer: 0x + 8 hex digits */
            out('0', ctx); out('x', ctx); count += 2;
            itoa((int32_t)(uintptr_t)va_arg(ap, void *), buf, 16);
            width = 8; pad = '0'; left_align = 0;
            break;
        case 's': {
            const char *s = va_arg(ap, const char *);
            count += emit(out, ctx, s ? s : "(null)", width, ' ', left_align);
            continue;
        }
        case 'c': buf[0] = (char)va_arg(ap, int); buf[1] = '\0'; break;
        case '%': buf[0] = '%'; buf[1] = '\0'; break;
        case '\0': return count;               /* stray % at the end */
        default:  buf[0] = '%'; buf[1] = *fmt; buf[2] = '\0'; break;
        }
        count += emit(out, ctx, buf, width, pad, left_align);
    }
    return count;
}

/* ---- the three front ends ---- */

static void vga_out(char c, void *ctx)    { (void)ctx; vga_putc(c); }
static void serial_out(char c, void *ctx) { (void)ctx; serial_putc(c); }

struct sbuf { char *buf; size_t size, pos; };
static void buf_out(char c, void *ctx) {
    struct sbuf *b = ctx;
    if (b->pos + 1 < b->size) b->buf[b->pos] = c;
    b->pos++;
}

/* The console lock: one kprintf (or one SYS_WRITE) is printed as a whole,
 * never mixed with text from another task. Skipped before multitasking
 * starts and during a panic (nothing may block then). */
static struct mutex console = MUTEX_INIT("console");
static int panicking;

void console_lock(void)   { if (!panicking && task_current()) mutex_lock(&console); }
void console_unlock(void) { if (!panicking && task_current()) mutex_unlock(&console); }
void console_panic(void)  { panicking = 1; }

int kprintf(const char *fmt, ...) {
    console_lock();
    va_list ap; va_start(ap, fmt);
    int n = kvformat(vga_out, 0, fmt, ap);
    va_end(ap);
    console_unlock();
    return n;
}

int klog(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    int n = kvformat(serial_out, 0, fmt, ap);
    va_end(ap);
    return n;
}

int ksnprintf(char *buf, size_t size, const char *fmt, ...) {
    struct sbuf b = { buf, size, 0 };
    va_list ap; va_start(ap, fmt);
    int n = kvformat(buf_out, &b, fmt, ap);
    va_end(ap);
    if (size) buf[b.pos < size ? b.pos : size - 1] = '\0';
    return n;
}
