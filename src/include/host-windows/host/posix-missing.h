#ifndef VCC_HOST_POSIX_MISSING_H
#define VCC_HOST_POSIX_MISSING_H
/*
 * The POSIX and GNU names that neither MSVC's runtime nor MinGW-w64's has
 * (host/posix.h includes this one for MSVC, include/host-vcc/host/posix.h
 * alone for MinGW).
 */
#include <malloc.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/types.h>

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

inline int vasprintf(char **out, const char *format, va_list args)
{
    va_list again{};
    va_copy(again, args);
    int n = vsnprintf(nullptr, 0, format, again);
    va_end(again);
    if (n < 0)
        return -1;
    *out = static_cast<char *>(malloc(static_cast<size_t>(n) + 1));
    if (!*out)
        return -1;
    return vsnprintf(*out, static_cast<size_t>(n) + 1, format, args);
}

inline char *strcasestr(const char *hay, const char *needle)
{
    size_t n = strlen(needle);

    for (; *hay; hay++)
        if (!_strnicmp(hay, needle, n))
            return const_cast<char *>(hay);
    if (n == 0)
        return const_cast<char *>(hay);
    return nullptr;
}

inline size_t malloc_usable_size(void *p)
{
    return _msize(p);
}
#endif
