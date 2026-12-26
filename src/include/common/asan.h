/*
 * AddressSanitizer hooks for vcc's own allocators.  The bump regions live in
 * mmap'ed reservations that ASan does not track, so an ASan build poisons
 * what is not handed out yet and unpoisons each allocation as it goes out
 * (region.h).  Without ASan the functions do nothing and VCC_ASAN is false.
 *
 *   common::asan_poison(p, n)    reads and writes of [p, p+n) are reported
 *   common::asan_unpoison(p, n)  ... are allowed again
 *   VASAN_WINDOW           how far ahead of the allocation point a region
 *                          keeps its tail poisoned: poisoning writes one
 *                          shadow byte per 8 bytes, so a 4 GB reservation is
 *                          poisoned a window at a time, not at once
 */
#ifndef VCC_COMMON_ASAN_H
#define VCC_COMMON_ASAN_H

#include <stddef.h>

#if defined(__SANITIZE_ADDRESS__)
#define VCC_ASAN true
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define VCC_ASAN true
#endif
#endif
#ifndef VCC_ASAN
#define VCC_ASAN false
#endif

#if VCC_ASAN
#include <sanitizer/asan_interface.h>
#define VASAN_WINDOW (static_cast<size_t>(1) << 20)
#endif

namespace common
{
/* nothing without ASan */
#if VCC_ASAN
inline void asan_poison(const volatile void *p, size_t n)
{
    __asan_poison_memory_region(p, n);
}
inline void asan_unpoison(const volatile void *p, size_t n)
{
    __asan_unpoison_memory_region(p, n);
}
#else
inline void asan_poison(const volatile void *, size_t)
{
}
inline void asan_unpoison(const volatile void *, size_t)
{
}
#endif
} // namespace common

#endif
