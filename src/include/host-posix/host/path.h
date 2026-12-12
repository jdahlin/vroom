#ifndef VCC_HOST_PATH_H
#define VCC_HOST_PATH_H
/* port/path.h for POSIX: '/' only. */
#include <string.h>

namespace port
{

inline bool path_is_absolute(const char *path)
{
    return path[0] == '/';
}

inline const char *path_last_separator(const char *path)
{
    return strrchr(path, '/');
}

inline char *path_last_separator(char *path)
{
    return strrchr(path, '/');
}

} // namespace port
#endif
