/*
 * text-buffer.h: the appends of the code generator's hot path to a buffer
 * (common/buffer.h): the printer calls them for every operand.  They check the
 * bound and nothing else, and leave no NUL after the bytes.
 *
 * The generator's buffers are fixed, over a reservation of gigabytes (an mmap,
 * or a reused region of port/job-regions.h): one that is full fails the job.
 */
#ifndef VCC_COMMON_TEXT_BUFFER_H
#define VCC_COMMON_TEXT_BUFFER_H
#include <bit>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/memory.h"
#include "common/attributes.h"
#include "common/buffer.h"
#include "port/job-regions.h"

namespace common
{

static inline void vtext_init(common::Buffer *b, size_t cap)
{
    *b = {.p = static_cast<char *>(port::vreserve(cap, "vcc: mmap")),
          .cap = cap,
          .flags = common::VbufferFixed};
}

/* a buffer in a reused region (port/job-regions.h) */
static inline void vtext_region_init(common::Buffer *b, port::JobRegion *r,
                                     size_t cap, const char *name)
{
    *b = {.p = static_cast<char *>(port::job_region_acquire(r, cap, name)),
          .cap = cap,
          .flags = common::VbufferFixed};
}

static inline VNONNULL(1) void vtext_need(common::Buffer *b, size_t n)
{
    if (b->n + n > b->cap) [[unlikely]]
        if (!common::buffer_make_room(b, n))
            VBUG("vtext_* append to a sticky buffer");
}

static inline VNONNULL(1) void vtext_append(common::Buffer *b, const char *s,
                                            size_t n)
{
    common::vtext_need(b, n);
    memcpy(b->p + b->n, s, n);
    b->n += n;
}

static inline VNONNULL(1) void vtext_char_append(common::Buffer *b, char ch)
{
    common::vtext_need(b, 1);
    b->p[b->n++] = ch;
}

static inline void vtext_string_append(common::Buffer *b, const char *s)
{
    common::vtext_append(b, s, strlen(s));
}

static inline void vtext_unsigned_append_slow(common::Buffer *b, uint64_t v)
{
    char t[24];
    int i = 24;

    do
        t[--i] = static_cast<char>('0' + v % 10);
    while ((v /= 10));
    common::vtext_append(b, t + i, static_cast<size_t>(24 - i));
}

static inline void vtext_unsigned_append(common::Buffer *b, uint64_t v)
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

static inline void vtext_signed_append(common::Buffer *b, int64_t v)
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
static inline void vtext_hex_digits_append(common::Buffer *b, uint32_t v)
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
static inline void vtext_hex_prefixed_append(common::Buffer *b, uint64_t v)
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
static inline void vtext_name_append(common::Buffer *b, const char s[8])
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

} // namespace common
#endif
