/*
 * tbuf: the code generator's text buffer.  Its bytes are a fixed reservation
 * (an mmap, or a reused vjob_region region from port/job-regions.h), so a put only checks the
 * bound; running past it aborts.  The fast paths are inline: the printer
 * calls them for every operand.
 */
#ifndef VCC_COMMON_TEXT_BUFFER_H
#define VCC_COMMON_TEXT_BUFFER_H
#include <bit>

#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/memory.h"
#include "common/attributes.h"
#include "port/job-regions.h"

namespace common
{

struct Tbuf {
    char *p;
    size_t n, cap;
};

static inline void vtext_init(common::Tbuf *b, size_t cap)
{
    b->p = static_cast<char *>(port::vreserve(cap, "vcc: mmap"));
    b->n = 0;
    b->cap = cap;
}

/* a buffer in a reused region (port/job-regions.h) */
static inline void vtext_region_init(common::Tbuf *b, port::JobRegion *r,
                                     size_t cap, const char *name)
{
    b->p = static_cast<char *>(port::job_region_acquire(r, cap, name));
    b->n = 0;
    b->cap = cap;
}

static inline VNONNULL(1) void vtext_need(common::Tbuf *b, size_t n)
{
    if (b->n + n > b->cap) [[unlikely]]
        common::job_fail("emitter text buffer full");
}

static inline VNONNULL(1) void vtext_append(common::Tbuf *b, const char *s,
                                            size_t n)
{
    common::vtext_need(b, n);
    memcpy(b->p + b->n, s, n);
    b->n += n;
}

static inline VNONNULL(1) void vtext_char_append(common::Tbuf *b, char ch)
{
    common::vtext_need(b, 1);
    b->p[b->n++] = ch;
}

static inline void vtext_string_append(common::Tbuf *b, const char *s)
{
    common::vtext_append(b, s, strlen(s));
}

static inline void vtext_unsigned_append_slow(common::Tbuf *b, uint64_t v)
{
    char t[24];
    int i = 24;

    do
        t[--i] = static_cast<char>('0' + v % 10);
    while ((v /= 10));
    common::vtext_append(b, t + i, static_cast<size_t>(24 - i));
}

static inline void vtext_unsigned_append(common::Tbuf *b, uint64_t v)
{
    if (v < 10) [[likely]] {
        common::vtext_char_append(b, static_cast<char>('0' + v));
    } else if (v < 100) {
        common::vtext_need(b, 2);
        b->p[b->n] = static_cast<char>('0' + v / 10);
        b->p[b->n + 1] = static_cast<char>('0' + v % 10);
        b->n += 2;
    } else {
        common::vtext_unsigned_append_slow(b, v);
    }
}

static inline void vtext_signed_append(common::Tbuf *b, int64_t v)
{
    if (v < 0) {
        common::vtext_char_append(b, '-');
        common::vtext_unsigned_append(b, static_cast<uint64_t>(0) -
                                             static_cast<uint64_t>(v));
    } else {
        common::vtext_unsigned_append(b, static_cast<uint64_t>(v));
    }
}

/* lower-case hex digits, no prefix: label numbers */
static inline void vtext_hex_digits_append(common::Tbuf *b, uint32_t v)
{
    int n = 0;
    if (v) {
        n = (35 - std::countl_zero(v)) >> 2;
    } else {
        n = 1;
    }
    char *p = nullptr;

    common::vtext_need(b, 8);
    p = b->p + b->n;
    for (int i = n - 1; i >= 0; i--, v >>= 4)
        p[i] = "0123456789abcdef"[v & 15];
    b->n += static_cast<size_t>(n);
}

/* 0x and lower-case hex digits */
static inline void vtext_hex_prefixed_append(common::Tbuf *b, uint64_t v)
{
    char t[20];
    int i = 20;

    do
        t[--i] = "0123456789abcdef"[v & 15];
    while ((v >>= 4));
    t[--i] = 'x';
    t[--i] = '0';
    common::vtext_append(b, t + i, static_cast<size_t>(20 - i));
}

/* a name from a char[8] table: one 8-byte copy, the length from the first zero byte */
static inline void vtext_name_append(common::Tbuf *b, const char s[8])
{
    uint64_t w = 0, z = 0;

    memcpy(&w, s, 8);
    common::vtext_need(b, 8);
    memcpy(b->p + b->n, &w, 8);
    z = (w - 0x0101010101010101ull) & ~w & 0x8080808080808080ull;
    if (z) {
        b->n += static_cast<size_t>(std::countr_zero(z) >> 3);
    } else {
        b->n += 8;
    }
}

VFORMAT(2, 3)
static inline void vtext_format_append(common::Tbuf *b, const char *fmt, ...)
{
    va_list ap;
    int n = 0;
    /* the buffer is a reservation of gigabytes, and POSIX lets vsnprintf
       fail (EOVERFLOW) for a size above INT_MAX: Fil-C's libc does, glibc's
       and Alpine's musl do not */
    common::vtext_need(b, 512);
    size_t room = b->cap - b->n;
    if (room > INT_MAX)
        room = INT_MAX;
    va_start(ap, fmt);
    n = vsnprintf(b->p + b->n, room, fmt, ap);
    va_end(ap);
    if (n < 0) /* (never dropped: the line may be an instruction) */
        common::job_fail("emitter text: vsnprintf failed");
    if (static_cast<size_t>(n) >=
        room) /* vsnprintf returns the untruncated length */
        common::job_fail("emitter text buffer full");
    b->n += static_cast<size_t>(n);
}

} // namespace common
#endif
