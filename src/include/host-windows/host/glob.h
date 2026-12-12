#ifndef VCC_HOST_GLOB_H
#define VCC_HOST_GLOB_H
/* port/glob.h for Windows: no fnmatch, so the same patterns matched here. */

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

} // namespace port
#endif
