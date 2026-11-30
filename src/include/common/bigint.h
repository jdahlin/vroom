/*
 * Fixed-width integers of n 32-bit limbs, least significant first, in
 * two's complement: what the front end needs for _BitInt and for constants
 * wider than 64 bits.  The caller owns every buffer and there is no global
 * state.  All operands of one call have n limbs unless stated.
 *
 *   vbi_nz(a, n)                  a is not zero
 *   vbi_norm(a, n, bits, sign)    wrap a to `bits` bits: sign- or zero-extend the top limb and fill the rest
 *   vbi_copy(d, n, a, m, neg)     d = a (m limbs), extended with the sign bit when neg
 *   vbi_cmp(a, b, n)              -1, 0 or 1, as unsigned
 *   vbi_neg, vbi_add, vbi_sub, vbi_mul    d = -a, a + b, a - b, a * b (low n limbs)
 *   vbi_shift(d, a, n, shift, right, neg) shift left or right (arithmetic when neg)
 *   vbi_div(q, r, a, b, n, divisor)       unsigned division; r needs n + 1 limbs and scratch divisor n + 1
 */
#ifndef VCC_COMMON_BIGINT_H
#define VCC_COMMON_BIGINT_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>

namespace common
{
static inline bool vbi_nz(const uint32_t *a, size_t n)
{
    uint32_t x = 0;
    for (size_t i = 0; i < n; i++)
        x |= a[i];
    return x != 0;
}
static inline void vbi_norm(uint32_t *a, size_t n, unsigned bits, bool sign)
{
    size_t last = (bits - 1) / 32;
    unsigned used = (bits - 1) % 32 + 1;
    bool neg = sign && ((a[last] >> (used - 1)) & 1);
    if (used < 32)
        a[last] =
            (a[last] & ((1u << used) - 1)) | (neg ? ~((1u << used) - 1) : 0);
    for (size_t i = last + 1; i < n; i++) {
        if (neg) {
            a[i] = UINT32_MAX;
        } else {
            a[i] = 0;
        }
    }
}
static inline void vbi_copy(uint32_t *d, size_t n, const uint32_t *a, size_t m,
                            bool neg)
{
    for (size_t i = 0; i < n; i++) {
        if (i < m) {
            d[i] = a[i];
        } else if (neg) {
            d[i] = UINT32_MAX;
        } else {
            d[i] = 0;
        }
    }
}
static inline int vbi_cmp(const uint32_t *a, const uint32_t *b, size_t n)
{
    while (n--)
        if (a[n] != b[n]) {
            if (a[n] > b[n]) {
                return 1;
            } else {
                return -1;
            }
        }
    return 0;
}
static inline void vbi_neg(uint32_t *d, const uint32_t *a, size_t n)
{
    uint64_t c = 1;
    for (size_t i = 0; i < n; i++) {
        c += static_cast<uint64_t>(static_cast<uint32_t>(~a[i]));
        d[i] = static_cast<uint32_t>(c);
        c >>= 32;
    }
}
static inline void vbi_add(uint32_t *d, const uint32_t *a, const uint32_t *b,
                           size_t n)
{
    uint64_t c = 0;
    for (size_t i = 0; i < n; i++) {
        c += static_cast<uint64_t>(a[i]) + b[i];
        d[i] = static_cast<uint32_t>(c);
        c >>= 32;
    }
}
static inline void vbi_sub(uint32_t *d, const uint32_t *a, const uint32_t *b,
                           size_t n)
{
    uint64_t borrow = 0;
    for (size_t i = 0; i < n; i++) {
        uint64_t r = static_cast<uint64_t>(a[i]) - b[i] - borrow;
        borrow =
            static_cast<uint64_t>(a[i]) < static_cast<uint64_t>(b[i]) + borrow;
        d[i] = static_cast<uint32_t>(r);
    }
}
static inline void vbi_mul(uint32_t *d, const uint32_t *a, const uint32_t *b,
                           size_t n)
{
    memset(d, 0, n * 4);
    for (size_t i = 0; i < n; i++) {
        uint64_t carry = 0;
        for (size_t j = 0; j < n - i; j++) {
            uint64_t v = static_cast<uint64_t>(a[i]) * b[j] + d[i + j] + carry;
            d[i + j] = static_cast<uint32_t>(v);
            carry = v >> 32;
        }
    }
}
static inline void vbi_shift(uint32_t *d, const uint32_t *a, size_t n,
                             uint64_t shift, bool right, bool neg)
{
    size_t word = static_cast<size_t>(shift / 32);
    unsigned bit = static_cast<unsigned>(shift % 32);
    uint32_t fill;
    if (neg) {
        fill = UINT32_MAX;
    } else {
        fill = 0;
    }
    for (size_t i = 0; i < n; i++) {
        if (right) {
            size_t k = i + word;
            uint32_t lo = k < n ? a[k] : fill, hi = k + 1 < n ? a[k + 1] : fill;
            if (bit) {
                d[i] = (lo >> bit) | (hi << (32 - bit));
            } else {
                d[i] = lo;
            }
        } else {
            uint32_t lo = i >= word ? a[i - word] : 0,
                     hi = i > word ? a[i - word - 1] : 0;
            if (bit) {
                d[i] = (lo << bit) | (hi >> (32 - bit));
            } else {
                d[i] = lo;
            }
        }
    }
}
/* Unsigned restoring division; r needs n+1 words and scratch divisor n+1. */
static inline void vbi_div(uint32_t *q, uint32_t *r, const uint32_t *a,
                           const uint32_t *b, size_t n, uint32_t *divisor)
{
    memset(q, 0, n * 4);
    memset(r, 0, (n + 1) * 4);
    memcpy(divisor, b, n * 4);
    divisor[n] = 0;
    for (size_t bit = n * 32; bit--;) {
        uint32_t c = (a[bit / 32] >> (bit % 32)) & 1;
        for (size_t i = 0; i <= n; i++) {
            uint32_t next = r[i] >> 31;
            r[i] = (r[i] << 1) | c;
            c = next;
        }
        if (common::vbi_cmp(r, divisor, n + 1) >= 0) {
            common::vbi_sub(r, r, divisor, n + 1);
            q[bit / 32] |= 1u << (bit % 32);
        }
    }
}

} // namespace common
#endif
