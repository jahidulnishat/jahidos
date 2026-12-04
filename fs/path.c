/* path.c - join a current directory and a path into a clean absolute path.
 * "." parts are dropped, ".." removes the part before it (never above
 * "/"), and repeated slashes collapse. The filesystem then only ever
 * sees paths like "/docs/notes.txt". */
#include "fs/path.h"
#include "lib/string.h"

/* Append the parts of `s` to out[0..*len). Returns -1 if out is too small. */
static int add_parts(const char *s, char *out, int *len, int size) {
    while (*s) {
        while (*s == '/') s++;
        if (!*s) break;
        const char *part = s;
        while (*s && *s != '/') s++;
        int n = (int)(s - part);
        if (n == 1 && part[0] == '.') continue;
        if (n == 2 && part[0] == '.' && part[1] == '.') {
            while (*len > 0 && out[--*len] != '/') { }   /* drop the last part */
            continue;
        }
        if (*len + 1 + n >= size) return -1;
        out[(*len)++] = '/';
        memcpy(out + *len, part, (size_t)n);
        *len += n;
    }
    return 0;
}

int path_resolve(const char *cwd, const char *path, char *out, int size) {
    int len = 0;                       /* out has no trailing '/'; "" = root for now */
    if (size < 2) return -1;
    if (path[0] != '/' && cwd && add_parts(cwd, out, &len, size) < 0) return -1;
    if (add_parts(path, out, &len, size) < 0) return -1;
    if (len == 0) out[len++] = '/';
    out[len] = '\0';
    return 0;
}

const char *path_basename(const char *path) {
    const char *base = path;
    for (const char *p = path; *p; p++) if (*p == '/' && p[1]) base = p + 1;
    return base;
}
