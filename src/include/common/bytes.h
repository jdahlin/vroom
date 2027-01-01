/*
 * Unaligned loads and stores of integers in a byte stream, and alignment of
 * offsets.
 *
 * vbytes_load_u16/32/64 and vbytes_store_u16/32/64 read and write little-endian
 * values at any address (the formats of the targets, ELF and Mach-O, are little-endian);
 * the `_be` forms are big-endian (archive headers).  Both are correct on
 * either host byte order; the compiler turns them into one load or store.
 * common::bytes_store(p, v, n) writes the low n bytes of v, little-endian.
 *
 * valign_up(v, a) rounds v up to a multiple of a.  valign_skew(v, a, skew)
 * rounds v up to the next value that is skew modulo a (a segment whose file
 * offset and address must agree modulo the page size).  Both are defined for
 * every a: 0 and 1 mean no alignment, and a need not be a power of two.
 * common::align_up_power(v, a), for an a that is one, divides nothing.
 */
#ifndef VCC_COMMON_BYTES_H
#define VCC_COMMON_BYTES_H

#include <bit>
#include <stdint.h>
#include <string.h>
#include <type_traits>

namespace common
{

/* v as stored in little-endian (big-endian) byte order, and back */
template <class T> inline T vbytes_little_(T v)
{
    if constexpr (std::endian::native == std::endian::big)
        return std::byteswap(v);
    return v;
}
template <class T> inline T vbytes_big_(T v)
{
    if constexpr (std::endian::native == std::endian::little)
        return std::byteswap(v);
    return v;
}

/* v with its 64 bits in the opposite order (bit 0 becomes bit 63) */
inline uint64_t vbits_reverse_u64(uint64_t v)
{
    /* swap bits, pairs and nibbles, then the bytes: clang and gcc turn the
       idiom into the CPU's bit-reverse where there is one */
    v = ((v >> 1) & 0x5555555555555555u) | ((v & 0x5555555555555555u) << 1);
    v = ((v >> 2) & 0x3333333333333333u) | ((v & 0x3333333333333333u) << 2);
    v = ((v >> 4) & 0x0f0f0f0f0f0f0f0fu) | ((v & 0x0f0f0f0f0f0f0f0fu) << 4);
    return std::byteswap(v);
}

#define VBYTES_ACCESS_(bits)                                                   \
    inline uint##bits##_t vbytes_load_u##bits(const void *p)                   \
    {                                                                          \
        uint##bits##_t v;                                                      \
        memcpy(&v, p, sizeof v);                                               \
        return vbytes_little_(v);                                              \
    }                                                                          \
    inline uint##bits##_t vbytes_load_u##bits##_be(const void *p)              \
    {                                                                          \
        uint##bits##_t v;                                                      \
        memcpy(&v, p, sizeof v);                                               \
        return vbytes_big_(v);                                                 \
    }                                                                          \
    inline void vbytes_store_u##bits(void *p, uint##bits##_t v)                \
    {                                                                          \
        v = vbytes_little_(v);                                                 \
        memcpy(p, &v, sizeof v);                                               \
    }                                                                          \
    inline void vbytes_store_u##bits##_be(void *p, uint##bits##_t v)           \
    {                                                                          \
        v = vbytes_big_(v);                                                    \
        memcpy(p, &v, sizeof v);                                               \
    }

VBYTES_ACCESS_(16)
VBYTES_ACCESS_(32)
VBYTES_ACCESS_(64)
#undef VBYTES_ACCESS_

/* text as the bytes it is made of: opcode bytes written as a string literal, a file's text */
inline const uint8_t *text_bytes(const char *text)
{
    return static_cast<const uint8_t *>(static_cast<const void *>(text));
}

/* the T at p: of a mapped file, of a record written as bytes, or what lies
   behind a header in one allocation.  The one place that says what raw bytes
   are; p is aligned for a T */
template <class T> const T *object_at(const void *p)
{
    return static_cast<const T *>(p);
}
template <class T> T *object_at(void *p)
{
    return static_cast<T *>(p);
}

/* the low n bytes of v, of any unsigned type (past its last: zeros) */
template <class T> inline void bytes_store(uint8_t *p, T v, int n)
{
    for (int i = 0; i < n; i++) {
        p[i] = static_cast<uint8_t>(v);
        if constexpr (sizeof(T) == 1)
            v = 0; /* (cl warns of the shift) */
        else
            v = static_cast<T>(v >> 8);
    }
}

/* v rounded up to a multiple of a, a power of two */
template <class T> constexpr T align_up_power(T v, std::type_identity_t<T> a)
{
    return (v + a - 1) & ~(a - 1);
}

constexpr uint64_t valign_up(uint64_t v, uint64_t a)
{
    if (a <= 1) {
        return v;
    }
    return (v + a - 1) / a * a;
}

constexpr uint64_t valign_skew(uint64_t v, uint64_t a, uint64_t skew)
{
    if (a <= 1)
        return v;
    skew %= a;
    return (v + a - 1 - skew) / a * a + skew;
}

} // namespace common

#endif
