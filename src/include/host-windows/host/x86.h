#ifndef VCC_HOST_X86_H
#define VCC_HOST_X86_H
/* The x86 instructions the host code asks for, as MSVC's intrinsics. */
#include <intrin.h>
#include <nmmintrin.h>
#include <stdint.h>

namespace port::host
{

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

} // namespace port::host
#endif
