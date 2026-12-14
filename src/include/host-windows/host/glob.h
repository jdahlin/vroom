#ifndef VCC_HOST_GLOB_H
#define VCC_HOST_GLOB_H
/* port/glob.h for Windows: no fnmatch, so the same patterns matched here. */
#include <host/path.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

namespace port
{

inline bool glob_match(const char *pattern, const char *name)
{
    while (*pattern) {
        char c = *pattern;

        if (c == '*') {
            while (pattern[1] == '*')
                pattern++;
            for (const char *rest = name;; rest++) {
                if (glob_match(pattern + 1, rest))
                    return true;
                if (!*rest)
                    return false;
            }
        }
        if (!*name)
            return false;
        if (c == '?') {
            pattern++;
            name++;
        } else if (c == '[') {
            const char *set = pattern + 1;
            bool negate = *set == '!' || *set == '^';
            bool found = false;

            if (negate)
                set++;
            for (bool first = true; *set && (*set != ']' || first);
                 first = false) {
                if (set[1] == '-' && set[2] && set[2] != ']') {
                    if (*name >= *set && *name <= set[2])
                        found = true;
                    set += 3;
                } else {
                    if (*name == *set)
                        found = true;
                    set++;
                }
            }
            if (!*set)
                return false; /* no closing bracket */
            if (found == negate)
                return false;
            pattern = set + 1;
            name++;
        } else {
            if (c == '\\' && pattern[1])
                c = *++pattern;
            if (c != *name)
                return false;
            pattern++;
            name++;
        }
    }
    return !*name;
}

/*
 * The last path (in sorted order) that matches a pattern, copied to out; false if none.  The wildcards are in the
 * last component only: the directories of the patterns that name host tools have none on Windows.
 */
inline bool glob_last(const char *pattern, char *out, size_t cap)
{
    WIN32_FIND_DATAA data;
    HANDLE find = FindFirstFileA(pattern, &data);
    char last[MAX_PATH] = {};
    bool found = false;

    if (find == INVALID_HANDLE_VALUE)
        return false;
    do {
        if (strcmp(last, data.cFileName) < 0) {
            snprintf(last, sizeof last, "%s", data.cFileName);
            found = true;
        }
    } while (FindNextFileA(find, &data));
    FindClose(find);
    if (!found)
        return false;
    const char *slash = port::path_last_separator(pattern);
    int n = snprintf(out, cap, "%.*s%s",
                     slash ? static_cast<int>(slash - pattern + 1) : 0, pattern,
                     last);
    return n >= 0 && n < static_cast<int>(cap);
}

} // namespace port
#endif
