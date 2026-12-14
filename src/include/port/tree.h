/*
 * Whole directory trees, over port/fd.h: `rm -rf` and `mkdir -p`.
 *
 *   tree_remove(path)   the path and everything below it; true when it is gone (also when it never was)
 *   file_copy(from, to) a file's bytes as a new file
 *   tree_copy(from, to) the directory `from` (files and directories) as `to`, a new directory
 *   tree_make(path)     the directory and the parents that are missing; true when it exists
 */
#ifndef VCC_PORT_TREE_H
#define VCC_PORT_TREE_H
#include "port/fd.h"
#include <stdio.h>
#include <string.h>

namespace port
{

inline bool tree_remove(const char *path)
{
    FileStat st;

    if (path_stat_link(path, &st))
        return true;
    if (!mode_is_directory(st.st_mode))
        return path_remove(path) == 0;
    {
        DirList entries(path);

        while (const char *name = entries.next()) {
            char child[4096];

            if (!strcmp(name, ".") || !strcmp(name, ".."))
                continue;
            snprintf(child, sizeof child, "%s/%s", path, name);
            if (!tree_remove(child))
                return false;
        }
    }
    return path_remove_directory(path) == 0;
}

inline bool tree_make(const char *path)
{
    char prefix[4096];
    size_t length = strlen(path);
    FileStat st;

    if (length >= sizeof prefix)
        return false;
    memcpy(prefix, path, length + 1);
    for (size_t i = 1; i < length; i++) {
        if (prefix[i] != '/')
            continue;
        prefix[i] = 0;
        path_make_directory(prefix);
        prefix[i] = '/';
    }
    path_make_directory(path);
    return !path_stat(path, &st) && mode_is_directory(st.st_mode);
}

inline bool file_copy(const char *from, const char *to)
{
    int in = file_open_read(from);
    int out = file_create(to);
    char buffer[65536];
    intptr_t n;
    bool ok = in >= 0 && out >= 0;

    while (ok && (n = file_read_bytes(in, buffer, sizeof buffer)) > 0)
        ok = file_write_bytes(out, buffer, static_cast<size_t>(n)) == n;
    if (in >= 0)
        file_close(in);
    if (out >= 0)
        file_close(out);
    return ok;
}

/* two files with the same bytes */
inline bool file_equal(const char *a, const char *b)
{
    int x = file_open_read(a);
    int y = file_open_read(b);
    char left[65536], right[65536];
    bool same = x >= 0 && y >= 0;

    while (same) {
        intptr_t n = file_read_bytes(x, left, sizeof left);
        intptr_t m = file_read_bytes(y, right, sizeof right);

        same = n == m && n >= 0 && !memcmp(left, right, static_cast<size_t>(n));
        if (n <= 0)
            break;
    }
    if (x >= 0)
        file_close(x);
    if (y >= 0)
        file_close(y);
    return same;
}

inline bool tree_copy(const char *from, const char *to)
{
    if (!tree_make(to))
        return false;
    DirList entries(from);

    while (const char *name = entries.next()) {
        char source[4096], target[4096];
        FileStat st;

        if (!strcmp(name, ".") || !strcmp(name, ".."))
            continue;
        snprintf(source, sizeof source, "%s/%s", from, name);
        snprintf(target, sizeof target, "%s/%s", to, name);
        if (path_stat(source, &st))
            return false;
        if (mode_is_directory(st.st_mode)) {
            if (!tree_copy(source, target))
                return false;
            continue;
        }
        if (!file_copy(source, target))
            return false;
    }
    return true;
}

} // namespace port
#endif
