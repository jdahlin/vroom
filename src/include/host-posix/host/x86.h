#ifndef VCC_HOST_X86_H
#define VCC_HOST_X86_H
/* The x86 instructions the host code asks for (cpuid, xgetbv, crc32), as inline assembly. */
#include <stdint.h>

namespace port::host
{

#if defined(__x86_64__) || defined(__i386__)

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
/* not an x86 host: no instruction to ask; the callers' tables see none */
inline void x86_cpuid(unsigned, unsigned, unsigned *a, unsigned *b, unsigned *c,
                      unsigned *d)
{
    *a = *b = *c = *d = 0;
}

inline void x86_xgetbv0(unsigned *a, unsigned *d)
{
    *a = *d = 0;
}

inline uint32_t x86_crc32_u8(uint32_t h, uint8_t)
{
    return h;
}

inline uint32_t x86_crc32_u64(uint32_t h, uint64_t)
{
    return h;
}
#endif

} // namespace port::host
#endif
