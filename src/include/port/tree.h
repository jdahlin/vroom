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
#include "port/file.h"
#include <array>
#include <stdio.h>
#include <string.h>

namespace port
{

/* ".", "..", the root and a path that ends in them are never a tree to remove: the files would go before the
   directory's own removal fails */
inline bool tree_path_protected(const char *path)
{
    size_t length = strlen(path);

    while (length > 1 && (path[length - 1] == '/' || path[length - 1] == '\\'))
        length--;
    size_t start = length;
    while (start > 0 && path[start - 1] != '/' && path[start - 1] != '\\')
        start--;
    size_t last = length - start;
    return length == 0 || (last == 1 && path[start] == '.') ||
           (last == 2 && path[start] == '.' && path[start + 1] == '.') ||
           (length == 1 && (path[0] == '/' || path[0] == '\\'));
}

inline bool tree_remove(const char *path)
{
    FileStat st = {};

    if (tree_path_protected(path))
        return false;
    if (path_stat_link(path, &st))
        return true;
    if (!mode_is_directory(st.st_mode))
        return path_remove(path) == 0 || path_remove_directory(path) == 0;
    {
        DirList entries(path);

        while (const char *name = entries.next()) {
            std::array<char, 4096> child = {};

            if (!strcmp(name, ".") || !strcmp(name, ".."))
                continue;
            snprintf(child.data(), child.size(), "%s/%s", path, name);
            if (!tree_remove(child.data()))
                return false;
        }
    }
    return path_remove_directory(path) == 0;
}

inline bool tree_make(const char *path)
{
    std::array<char, 4096> prefix = {};
    size_t length = strlen(path);
    FileStat st = {};

    if (length >= prefix.size())
        return false;
    memcpy(prefix.data(), path, length + 1);
    for (size_t i = 1; i < length; i++) {
        if (prefix[i] != '/')
            continue;
        prefix[i] = 0;
        path_make_directory(prefix.data());
        prefix[i] = '/';
    }
    path_make_directory(path);
    return !path_stat(path, &st) && mode_is_directory(st.st_mode);
}

inline bool file_copy(const char *from, const char *to)
{
    int in = file_open_read(from);
    int out = file_create(to);
    std::array<char, 65536> buffer = {};
    intptr_t n = 0;
    bool ok = in >= 0 && out >= 0;

    while (ok && (n = file_read_bytes(in, buffer.data(), buffer.size())) > 0)
        ok = file_write_all(out, buffer.data(), static_cast<size_t>(n));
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
    std::array<char, 65536> left = {}, right = {};
    bool same = x >= 0 && y >= 0;

    while (same) {
        intptr_t n = file_read_bytes(x, left.data(), left.size());
        intptr_t m = file_read_bytes(y, right.data(), right.size());

        same = n == m && n >= 0 &&
               !memcmp(left.data(), right.data(), static_cast<size_t>(n));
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
        std::array<char, 4096> source = {}, target = {};
        FileStat st = {};

        if (!strcmp(name, ".") || !strcmp(name, ".."))
            continue;
        snprintf(source.data(), source.size(), "%s/%s", from, name);
        snprintf(target.data(), target.size(), "%s/%s", to, name);
        if (path_stat(source.data(), &st))
            return false;
        if (mode_is_directory(st.st_mode)) {
            if (!tree_copy(source.data(), target.data()))
                return false;
            continue;
        }
        if (!file_copy(source.data(), target.data()))
            return false;
    }
    return true;
}

} // namespace port
#endif
