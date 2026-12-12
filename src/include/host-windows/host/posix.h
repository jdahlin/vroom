#ifndef VCC_HOST_POSIX_H
#define VCC_HOST_POSIX_H
/*
 * POSIX and GNU names the Windows C runtime lacks, under their own names:
 * the compile line force-includes this header (/FIhost/posix.h) so that code
 * written against the POSIX names needs no #ifdef.  Names the runtime has
 * under another spelling forward to it; the rest are small functions.
 * (dprintf, mmap and the file API are host/file.h and host/memory.h.)
 */
#include <float.h>
#include <malloc.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

using ssize_t = intptr_t;
inline constexpr size_t PATH_MAX = 4096;

inline int strcasecmp(const char *a, const char *b)
{
    return _stricmp(a, b);
}
inline int strncasecmp(const char *a, const char *b, size_t n)
{
    return _strnicmp(a, b, n);
}

inline char *strndup(const char *s, size_t n)
{
    size_t length = strnlen(s, n);
    char *copy = static_cast<char *>(malloc(length + 1));

    if (!copy)
        return nullptr;
    memcpy(copy, s, length);
    copy[length] = 0;
    return copy;
}

inline char *strtok_r(char *s, const char *delimiters, char **state)
{
    return strtok_s(s, delimiters, state);
}

#include <host/posix-missing.h>
#endif
