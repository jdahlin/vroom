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

inline size_t strlcat(char *dst, const char *src, size_t size)
{
    size_t have = strnlen(dst, size);
    size_t want = strlen(src);

    if (have == size)
        return size + want;
    size_t room = size - have - 1;
    size_t copied = want < room ? want : room;
    memcpy(dst + have, src, copied);
    dst[have + copied] = 0;
    return have + want;
}

inline char *strtok_r(char *s, const char *delimiters, char **state)
{
    return strtok_s(s, delimiters, state);
}

inline char *strsep(char **state, const char *delimiters)
{
    char *start = *state;

    if (!start)
        return nullptr;
    char *end = start + strcspn(start, delimiters);
    if (*end) {
        *end = 0;
        *state = end + 1;
    } else {
        *state = nullptr;
    }
    return start;
}

inline void *memmem(const void *hay, size_t hay_size, const void *needle,
                    size_t needle_size)
{
    const char *h = static_cast<const char *>(hay);

    if (!needle_size)
        return const_cast<void *>(hay);
    for (size_t i = 0; hay_size >= needle_size && i <= hay_size - needle_size;
         i++)
        if (!memcmp(h + i, needle, needle_size))
            return const_cast<char *>(h + i);
    return nullptr;
}

inline ssize_t getline(char **line, size_t *capacity, FILE *f)
{
    size_t n = 0;
    int c;

    if (!*line || !*capacity) {
        *capacity = 120;
        *line = static_cast<char *>(realloc(*line, *capacity));
        if (!*line)
            return -1;
    }
    while ((c = fgetc(f)) != EOF) {
        if (n + 2 > *capacity) {
            char *bigger = static_cast<char *>(realloc(*line, *capacity * 2));
            if (!bigger)
                return -1;
            *line = bigger;
            *capacity *= 2;
        }
        (*line)[n++] = static_cast<char>(c);
        if (c == '\n')
            break;
    }
    if (!n)
        return -1;
    (*line)[n] = 0;
    return static_cast<ssize_t>(n);
}

inline tm *gmtime_r(const time_t *t, tm *out)
{
    return gmtime_s(out, t) ? nullptr : out;
}
inline tm *localtime_r(const time_t *t, tm *out)
{
    return localtime_s(out, t) ? nullptr : out;
}

inline size_t malloc_usable_size(void *p)
{
    return _msize(p);
}
#endif
