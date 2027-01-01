/*
 * zone-malloc.cpp: this program's malloc and its kind: glibc's, but for memory
 * that an image of the process is to have (port/image-zone.h).
 *
 * Boundary: v++ alone; the other programs have glibc's own.  Nothing where the
 * C library is another or a sanitizer has a malloc of its own.
 */
#include "common/asan.h"
#include "common/bytes.h"
#include "common/checked-arithmetic.h"
#include "port/image-zone.h"
#include "port/memory.h"

#include <bit>
#include <errno.h>
#ifdef __linux__
#include <malloc.h>
#include <sys/mman.h>
#include <unistd.h>
#endif
#include <stdlib.h>
#include <string.h>

#if defined(__has_feature)
#if __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer)
#define ZONE_MALLOC_NONE true
#endif
#endif

#if defined(__linux__) && defined(__GLIBC__) && !VCC_ASAN &&                   \
    !defined(__SANITIZE_THREAD__) && !defined(ZONE_MALLOC_NONE)

// glibc's names, and its headers' names of the parameters
// NOLINTBEGIN(bugprone-reserved-identifier,readability-identifier-naming,readability-inconsistent-declaration-parameter-name)
extern "C" {
void *__libc_malloc(size_t bytes);
void *__libc_calloc(size_t count, size_t bytes);
void *__libc_realloc(void *p, size_t bytes);
void __libc_free(void *p);
void *__libc_memalign(size_t alignment, size_t bytes);
}

using port::zone_has;
using port::zone_is_open;

namespace vxx
{

static void *or_no_memory(void *p)
{
    if (!p)
        errno = ENOMEM;
    return p;
}

} // namespace vxx

using vxx::or_no_memory;

extern "C" {

void *malloc(size_t bytes)
{
    if (zone_is_open) [[unlikely]]
        return or_no_memory(port::zone_allocate(bytes));
    return __libc_malloc(bytes);
}

void *calloc(size_t count, size_t bytes)
{
    if (zone_is_open) [[unlikely]] {
        size_t all = 0;
        if (common::overflow_multiply(count, bytes, &all))
            return or_no_memory(nullptr);
        return or_no_memory(port::zone_allocate(all));
    }
    return __libc_calloc(count, bytes);
}

void free(void *p)
{
    if (zone_has(p)) [[unlikely]]
        port::zone_release(p);
    else
        __libc_free(p);
}

void *realloc(void *p, size_t bytes)
{
    if (!p)
        return malloc(bytes);
    if (zone_has(p)) [[unlikely]]
        return or_no_memory(port::zone_reallocate(p, bytes));
    return __libc_realloc(p, bytes);
}

void *memalign(size_t alignment, size_t bytes)
{
    return __libc_memalign(alignment, bytes);
}
void *aligned_alloc(size_t alignment, size_t bytes)
{
    return __libc_memalign(alignment, bytes);
}
int posix_memalign(void **to, size_t alignment, size_t bytes)
{
    void *p = __libc_memalign(alignment, bytes);
    if (!p)
        return ENOMEM;
    *to = p;
    return 0;
}
}

// NOLINTEND(bugprone-reserved-identifier,readability-identifier-naming,readability-inconsistent-declaration-parameter-name)

namespace vxx
{

/* glibc's memory is not behind the program's data, where an address is a number
   like any other and port::zone_write would take data for it: the break cannot
   move, and glibc maps what it needs */
[[gnu::constructor]] static void zone_malloc_tell()
{
    const auto end = std::bit_cast<uintptr_t>(sbrk(0));
    const uintptr_t page = port::page_size();
    (void)mmap(std::bit_cast<void *>(common::align_up_power(end, page)), page,
               PROT_NONE,
               MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE |
                   MAP_FIXED_NOREPLACE,
               -1, 0);
    port::zone_serves_malloc = true;
}

} // namespace vxx

#endif
