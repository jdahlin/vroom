#ifndef VCC_HOST_GLOB_H
#define VCC_HOST_GLOB_H
/* port/glob.h for POSIX: the C library's fnmatch. */
#include <fnmatch.h>

namespace port
{

inline bool glob_match(const char *pattern, const char *name)
{
    return fnmatch(pattern, name, 0) == 0;
}

} // namespace port
#endif
