#ifndef VCC_HOST_GLOB_H
#define VCC_HOST_GLOB_H
/* port/glob.h for POSIX: the C library's fnmatch. */
#include <fnmatch.h>
#include <glob.h>
#include <stdio.h>

namespace port
{

inline bool glob_match(const char *pattern, const char *name)
{
    return fnmatch(pattern, name, 0) == 0;
}

/* the last path (in sorted order) that matches a pattern with wildcards in any component, copied to out; false if none */
inline bool glob_last(const char *pattern, char *out, size_t cap)
{
    glob_t g;
    bool found = false;

    if (glob(pattern, 0, nullptr, &g) == 0 && g.gl_pathc) {
        found = snprintf(out, cap, "%s", g.gl_pathv[g.gl_pathc - 1]) <
                static_cast<int>(cap);
    }
    globfree(&g);
    return found;
}

} // namespace port
#endif
