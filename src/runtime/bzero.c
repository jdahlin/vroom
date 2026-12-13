/*
 * bzero: the BSD function code and headers still call (the C library of the MSVC target, UCRT,
 * has memset only; a call of bzero or __builtin_bzero that is not folded reaches this).
 */
#include "runtime-internal.h"

#ifdef _WIN32
void bzero(void *s, unsigned long long n)
{
    volatile char *p = s;
    while (n--)
        *p++ = 0;
}
#endif
