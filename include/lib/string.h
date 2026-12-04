/* string.h - our own tiny versions of the libc string functions */
#ifndef LIB_STRING_H
#define LIB_STRING_H
#include <stddef.h>
#include <stdint.h>

void  *memset(void *dst, int value, size_t n);
void  *memcpy(void *dst, const void *src, size_t n);
int    memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);
int    strcmp(const char *a, const char *b);
int    strncmp(const char *a, const char *b, size_t n);
char  *itoa(int32_t value, char *buf, int base);   /* returns buf */
int    atoi(const char *s);                         /* decimal, optional '-' */

#endif
