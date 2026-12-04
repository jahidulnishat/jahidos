/* string.c - memory and string helpers (we have no libc in the kernel) */
#include "lib/string.h"

void *memset(void *dst, int value, size_t n) {
    uint8_t *d = dst;
    while (n--) *d++ = (uint8_t)value;
    return dst;
}

void *memcpy(void *dst, const void *src, size_t n) {
    uint8_t *d = dst;
    const uint8_t *s = src;
    while (n--) *d++ = *s++;
    return dst;
}

int memcmp(const void *a, const void *b, size_t n) {
    const uint8_t *x = a, *y = b;
    for (; n; n--, x++, y++) if (*x != *y) return *x - *y;
    return 0;
}

size_t strlen(const char *s) {
    size_t n = 0;
    while (s[n]) n++;
    return n;
}

int strcmp(const char *a, const char *b) {
    while (*a && *a == *b) { a++; b++; }
    return (uint8_t)*a - (uint8_t)*b;
}

int strncmp(const char *a, const char *b, size_t n) {
    while (n && *a && *a == *b) { a++; b++; n--; }
    return n ? (uint8_t)*a - (uint8_t)*b : 0;
}

/* Convert a number to text. Base 10 handles negatives, other bases are unsigned. */
char *itoa(int32_t value, char *buf, int base) {
    const char *digits = "0123456789abcdef";
    char tmp[33];
    int i = 0, neg = 0;
    uint32_t v = (uint32_t)value;

    if (base == 10 && value < 0) { neg = 1; v = -(uint32_t)value; }
    do { tmp[i++] = digits[v % base]; v /= base; } while (v);

    char *p = buf;
    if (neg) *p++ = '-';
    while (i) *p++ = tmp[--i];
    *p = '\0';
    return buf;
}

int atoi(const char *s) {
    int sign = 1, n = 0;
    if (*s == '-') { sign = -1; s++; }
    while (*s >= '0' && *s <= '9') n = n * 10 + (*s++ - '0');
    return sign * n;
}
