#ifndef VCC_HOST_PATH_H
#define VCC_HOST_PATH_H
/* port/path.h for Windows: '/' and '\\' separate, a drive letter starts an absolute path. */
#include <string.h>

namespace port
{

inline bool path_is_absolute(const char *path)
{
    return path[0] == '/' || path[0] == '\\' || (path[0] && path[1] == ':');
}

inline const char *path_last_separator(const char *path)
{
    const char *slash = strrchr(path, '/');
    const char *back = strrchr(path, '\\');

    if (!slash)
        return back;
    if (!back)
        return slash;
    if (slash > back)
        return slash;
    return back;
}

inline char *path_last_separator(char *path)
{
    return const_cast<char *>(path_last_separator(static_cast<const char *>(
        path))); /* const_cast: the same string, writable */
}

} // namespace port
#endif
