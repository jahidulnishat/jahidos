/* path.h - building clean absolute paths */
#ifndef FS_PATH_H
#define FS_PATH_H

/* cwd "/docs" + path "../a/./b" -> "/a/b". An absolute path ignores cwd.
 * Returns 0, or -1 if the result does not fit in `size` bytes. */
int path_resolve(const char *cwd, const char *path, char *out, int size);

/* The last part of a path: "/a/b.txt" -> "b.txt" */
const char *path_basename(const char *path);

#endif
