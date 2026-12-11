#ifndef VCC_HOST_STRINGS_H
#define VCC_HOST_STRINGS_H
/*
 * strcasecmp and strncasecmp, which POSIX has and the Windows C runtime
 * spells _stricmp and _strnicmp: the POSIX names, as a shim.
 */
#include <string.h>

inline int strcasecmp(const char *a, const char *b)
{
    return _stricmp(a, b);
}
inline int strncasecmp(const char *a, const char *b, size_t n)
{
    return _strnicmp(a, b, n);
}
#endif
