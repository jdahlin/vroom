/*
 * image-malloc.cpp: malloc and its family for the programs that can write or
 * map an image (doc/PLAN-pch.md P3).  While the zone is on, every block comes
 * from the zone's heap, so the C side's tables (a string index built by
 * `calloc`, a stdio buffer) are in the image like everything else; before it
 * and without it, glibc's allocator.  A block freed in the other allocator's
 * range goes back to the one that made it (the zone's range tells which).
 *
 * Linked into v++ only: the other tools never have a zone.
 */
#include "port/image-zone.h"
#include <errno.h>
#include <malloc.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include <algorithm>
#include "common/keep-extremum.h"

// NOLINTBEGIN(readability-identifier-naming): glibc's names
extern "C" {
void *__libc_malloc(size_t);
void *__libc_calloc(size_t, size_t);
void *__libc_realloc(void *, size_t);
void __libc_free(void *);
void *__libc_memalign(size_t, size_t);
}
// NOLINTEND(readability-identifier-naming)

namespace
{
inline bool in_zone(void *p)
{
    return port::image_zone_contains(p);
}
} // namespace

extern "C" {

void *malloc(size_t n)
{
    if (port::image_zone_on) [[unlikely]]
        return port::image_alloc(n);
    return __libc_malloc(n);
}

void *calloc(size_t n, size_t size)
{
    if (port::image_zone_on) [[unlikely]] {
        if (size && n > SIZE_MAX / size) {
            errno = ENOMEM;
            return nullptr;
        }
        return port::image_calloc(n, size);
    }
    return __libc_calloc(n, size);
}

void free(void *p)
{
    if (!p)
        return;
    if (in_zone(p)) [[unlikely]]
        port::image_free(p);
    else
        __libc_free(p);
}

void *realloc(void *p, size_t n)
{
    if (p && in_zone(p))
        return port::image_realloc(p, n);
    if (port::image_zone_on && p) {
        void *q = port::image_alloc(n);
        if (!q)
            return nullptr;
        size_t have = malloc_usable_size(p);
        common::keep_min(have, n);
        memcpy(q, p, have);
        __libc_free(p);
        return q;
    }
    if (port::image_zone_on)
        return port::image_alloc(n);
    return __libc_realloc(p, n);
}

/* alignments above the zone's 16 stay with glibc (not in the image) */
void *memalign(size_t alignment, size_t n)
{
    return __libc_memalign(alignment, n);
}

int posix_memalign(void **out, size_t alignment, size_t n)
{
    void *p = __libc_memalign(alignment, n);
    if (!p)
        return ENOMEM;
    *out = p;
    return 0;
}

void *aligned_alloc(size_t alignment, size_t n)
{
    return __libc_memalign(alignment, n);
}
}
