/*
 * vbuffer: growable bytes (and text), the one byte buffer of the tools.
 *
 * Append with vbuffer_append and its string and format forms; the bytes are
 * buffer.p[0 .. buffer.n), followed by a NUL that is not counted.  A zero
 * buffer (`vbuffer b = { 0 }`) is empty and ready: it grows by doubling from
 * 4096 bytes on the first append.  vbuffer_release gives the storage back.
 *
 * What happens when an append cannot be made (out of memory, a fixed buffer
 * full, a write error) is the buffer's flags:
 *   (none)           the job fails (common/fail.h: vout_of_memory, vjob_fail):
 *                    for code that cannot continue without the bytes
 *   VBUFFER_STICKY   `failed` is set and every later append does nothing and
 *                    returns false: for code in a scope that holds a VAUTO*
 *                    or VLOCK resource, or in the server, where a request must
 *                    fail but the process must not ;
 *                    the caller checks `failed` (or the result) once at the end
 * Orthogonal to it, where the bytes live:
 *   VBUFFER_FIXED    the storage is the caller's (vbuffer_fixed): the buffer
 *                    never grows, an append that does not fit fails
 *   VBUFFER_FD       the storage is the caller's and is written to fd when the
 *                    next append does not fit, and by vbuffer_flush
 *                    (vbuffer_fd); a write error fails
 *   VBUFFER_INLINE   the storage is the caller's until an append does not fit
 *                    (vbuffer_inline): the bytes then move to the heap and the
 *                    flag is cleared.  For a buffer that is usually short and
 *                    made often: no allocation until it outgrows its owner's
 *                    bytes.  Its owner frees b.p only when the flag is clear
 *
 * Fields keep short names (p, n, cap): they are read at about 500 sites.
 *
 * The appends of the code generator's hot path are in text-buffer.h: numbers and
 * names, and no NUL after the bytes.  vtest --check buffers: there is no other
 * growable buffer.
 */
#ifndef VCC_COMMON_BUFFER_H
#define VCC_COMMON_BUFFER_H

#include <stddef.h>
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <type_traits>

#include "port/fd.h"
#include "port/file.h"
#include "common/attributes.h"
#include "common/fail.h"

namespace common
{

enum { VbufferSticky = 1, VbufferFixed = 2, VbufferFd = 4, VbufferInline = 8 };
#define VBUFFER_STICKY_INIT {.flags = common::VbufferSticky}

struct Buffer {
    char *p;
    size_t n, cap; /* bytes used (without the NUL), bytes of storage */
    int fd;        /* VBUFFER_FD: where the bytes go */
    unsigned char flags;
    bool
        failed; /* an append failed (VBUFFER_STICKY: later appends do nothing) */
};

/* a buffer over `size` bytes of the caller's storage; fails when more is appended */
static inline VNONNULL(1, 2) void buffer_fixed(common::Buffer *b, char *storage,
                                               size_t size)
{
    b->p = storage;
    b->n = 0;
    b->cap = size;
    b->fd = -1;
    b->flags = common::VbufferFixed;
    b->failed = false;
    storage[0] = 0;
}

/* a buffer that starts in `size` bytes of the caller's storage and moves to the heap when more is appended */
static inline VNONNULL(1, 2) void buffer_inline(common::Buffer *b,
                                                char *storage, size_t size)
{
    b->p = storage;
    b->n = 0;
    b->cap = size;
    b->fd = -1;
    b->flags = common::VbufferInline;
    b->failed = false;
    storage[0] = 0;
}

/* the same, flushed to fd whenever the next append does not fit */
static inline VNONNULL(1, 2) void buffer_fd(common::Buffer *b, char *storage,
                                            size_t size, int fd)
{
    common::buffer_fixed(b, storage, size);
    b->fd = fd;
    b->flags |= common::VbufferFd;
}

/* vbuffer_fail and vbuffer_make_room are the out-of-line slow paths: static,
   not inline (GCC rejects noinline on an inline function), unused so a TU
   that does not call them is not warned */

/* a failure: the flag, and the job unless the buffer is sticky (what: errno's text is added when `with_errno`) */
VNOINLINE VCOLD VUNUSED static void
buffer_fail(common::Buffer *b, const char *what, bool with_errno)
{
    b->failed = true;
    if (b->flags & common::VbufferSticky)
        return;
    if (with_errno)
        common::job_fail_errno(what);
    common::job_fail(what);
}

/* write the bytes out (VBUFFER_FD); a write error fails the buffer */
static inline void buffer_flush(common::Buffer *b)
{
    if (b->failed || !(b->flags & common::VbufferFd))
        return;
    if (!port::file_write_all(b->fd, b->p, b->n)) {
        common::buffer_fail(b, "write error", true);
        return;
    }
    b->n = 0;
    b->p[0] = 0;
}

/* make room for `extra` more bytes and the NUL (it flushes, grows by doubling, or fails: see the flags) */
VNOINLINE VUNUSED static bool buffer_make_room(common::Buffer *b, size_t extra)
{
    size_t cap = 0;
    char *p = nullptr;

    if (b->flags & common::VbufferFd) {
        common::buffer_flush(b);
        if (b->failed)
            return false;
        if (extra + 1 <= b->cap)
            return true;
        common::buffer_fail(b, "a line is longer than the output buffer",
                            false);
        return false;
    }
    if (b->flags & common::VbufferFixed) {
        common::buffer_fail(b, "text too long for a fixed buffer", false);
        return false;
    }
    cap = 4096;
    if (b->cap && !(b->flags & common::VbufferInline))
        cap = b->cap * 2;
    while (cap < b->n + extra + 1)
        cap *= 2;
    /* the caller's bytes are copied, not given to realloc */
    if (b->flags & common::VbufferInline) {
        p = static_cast<char *>(malloc(cap));
        if (p)
            memcpy(p, b->p, b->n + 1);
    } else
        p = static_cast<char *>(realloc(b->p, cap));
    if (!p) {
        b->failed = true;
        if (!(b->flags & common::VbufferSticky))
            common::out_of_memory();
        return false;
    }
    b->p = p;
    b->cap = cap;
    b->flags &= static_cast<unsigned char>(~common::VbufferInline);
    return true;
}

static inline VNONNULL(1) bool buffer_reserve(common::Buffer *b, size_t extra)
{
    if (b->failed)
        return false;
    if (b->n + extra + 1 <= b->cap) [[likely]]
        return true;
    return common::buffer_make_room(b, extra);
}

/* append n bytes (n may be 0: the buffer then has storage and a NUL); false when the buffer has failed */
static inline VNONNULL(1) bool buffer_append(common::Buffer *b, const void *s,
                                             size_t n)
{
    if (!common::buffer_reserve(b, n))
        return false;
    if (n) /* (an empty append to an empty buffer: b->p is NULL, which memcpy must not get) */
        memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = 0;
    return true;
}

/* the bytes of a value, in the host's order */
template <typename T>
static inline bool buffer_value_append(common::Buffer *b, const T &value)
{
    static_assert(std::is_trivially_copyable_v<T> && !std::is_pointer_v<T>);
    return common::buffer_append(b, &value, sizeof(T));
}

/* zeros until the length is a multiple of `alignment` */
static inline bool buffer_align(common::Buffer *b, size_t alignment)
{
    size_t zeros = (alignment - b->n % alignment) % alignment;

    if (!common::buffer_reserve(b, zeros))
        return false;
    memset(b->p + b->n, 0, zeros + 1);
    b->n += zeros;
    return true;
}

/* the heap's storage given back, the buffer empty and as sticky as it was; the
   caller's stays its own */
static inline void buffer_release(common::Buffer *b)
{
    if (!(b->flags &
          (common::VbufferInline | common::VbufferFixed | common::VbufferFd)))
        free(b->p);
    *b = {.flags =
              static_cast<unsigned char>(b->flags & common::VbufferSticky)};
}

static inline bool buffer_string_append(common::Buffer *b, const char *s)
{
    return common::buffer_append(b, s, strlen(s));
}

VFORMAT(2, 3)
static inline bool buffer_format_append(common::Buffer *b, const char *fmt, ...)
{
    va_list ap, again;
    size_t room = 0;
    if (b->failed || !b->p) {
        room = 0;
    } else {
        room = b->cap - b->n;
    }
    int len = 0;

    /* (POSIX lets vsnprintf fail for a size above INT_MAX: Fil-C's libc does) */
    if (room > INT_MAX)
        room = INT_MAX;
    va_start(ap, fmt);
    va_copy(again, ap);
    char *selected = nullptr;
    if (room) {
        selected = b->p + b->n;
    } else {
        selected = nullptr;
    }
    len = vsnprintf(selected, room, fmt,
                    ap); /* the whole length: nothing is cut */
    va_end(ap);
    if (len < 0 || b->failed) {
        va_end(again);
        if (!b->failed) /* (never dropped: it may be an instruction) */
            common::buffer_fail(b, "vsnprintf failed", false);
        return false;
    }
    if (static_cast<size_t>(len) < room) {
        b->n += static_cast<size_t>(len);
    } else if (common::buffer_reserve(b, static_cast<size_t>(len))) {
        vsnprintf(b->p + b->n, static_cast<size_t>(len) + 1, fmt, again);
        b->n += static_cast<size_t>(len);
    } else {
        va_end(again);
        return false;
    }
    va_end(again);
    return true;
}

} // namespace common
#endif
