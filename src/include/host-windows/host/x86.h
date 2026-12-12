#ifndef VCC_HOST_X86_H
#define VCC_HOST_X86_H
/* The x86 instructions the host code asks for: MSVC's intrinsics under cl, inline assembly (as the POSIX
   host's) under a compiler with GNU syntax (clang, vcc), which needs no intrinsics header of MSVC's. */
#include <stdint.h>
#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#include <nmmintrin.h>
#endif

namespace port::host
{

#if !defined(_MSC_VER) || defined(__clang__)

inline void x86_cpuid(unsigned leaf, unsigned sub, unsigned *a, unsigned *b,
                      unsigned *c, unsigned *d)
{
    __asm__ volatile("cpuid"
                     : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d)
                     : "a"(leaf), "c"(sub));
}

inline void x86_xgetbv0(unsigned *a, unsigned *d)
{
    __asm__ volatile("xgetbv" : "=a"(*a), "=d"(*d) : "c"(0));
}

inline uint32_t x86_crc32_u8(uint32_t h, uint8_t b)
{
    __asm__("crc32b %1, %0" : "+r"(h) : "r"(b));
    return h;
}

inline uint32_t x86_crc32_u64(uint32_t h, uint64_t w)
{
    uint64_t crc = h;

    __asm__("crc32q %1, %0" : "+r"(crc) : "r"(w));
    return static_cast<uint32_t>(crc);
}

#else

inline void x86_cpuid(unsigned leaf, unsigned sub, unsigned *a, unsigned *b,
                      unsigned *c, unsigned *d)
{
    int r[4];

    __cpuidex(r, static_cast<int>(leaf), static_cast<int>(sub));
    *a = static_cast<unsigned>(r[0]);
    *b = static_cast<unsigned>(r[1]);
    *c = static_cast<unsigned>(r[2]);
    *d = static_cast<unsigned>(r[3]);
}

inline void x86_xgetbv0(unsigned *a, unsigned *d)
{
    uint64_t v = _xgetbv(0);

    *a = static_cast<unsigned>(v);
    *d = static_cast<unsigned>(v >> 32);
}

inline uint32_t x86_crc32_u8(uint32_t h, uint8_t b)
{
    return _mm_crc32_u8(h, b);
}

inline uint32_t x86_crc32_u64(uint32_t h, uint64_t w)
{
    return static_cast<uint32_t>(_mm_crc32_u64(h, w));
}

#endif

} // namespace port::host
#endif
