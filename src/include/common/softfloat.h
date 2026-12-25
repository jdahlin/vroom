/* IEEE binary128 on the host, as bits in a f128_u: the long double of aarch64
   Linux, for constants that must be parsed and folded at that precision.
   x86's 80-bit long double (x87 extended: binary128's exponent, 64-bit
   significand) is held in the same layout with the low 49 fraction bits
   zero: the ...p functions round to p fraction bits, 112 or 63 (VSOFTFLOAT_X87_80).
   Integer arithmetic only, round to nearest even, no exception flags (the
   tf soft float in test/rt is the same algorithm).  Header-only: frontend/c/ and
   codegen/ each include it. */
#ifndef VCC_COMMON_SOFTFLOAT_H
#define VCC_COMMON_SOFTFLOAT_H
#include "common/int128.h"
#include <algorithm>
#include <bit>

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "common/attributes.h"
#include "common/fail.h"
#include "common/span.h"

namespace common
{

using F128I = common::Int128; // NOLINT(readability-identifier-naming)
using F128U = common::UInt128;
#define F128_UNUSED VUNUSED
#define Q_M112 (((common::F128U)1 << 112) - 1)
#define Q_SIGN ((common::F128U)1 << 127)

/* Encode a NaN payload from the string argument of a compiler builtin.
   The destination format has p fraction bits. */
F128_UNUSED static bool softfloat_nan_payload(const char *text, int p,
                                              bool signaling, F128U *bits)
{
    F128U payload = 0;
    unsigned base = 10;
    bool valid = true;
    if (text[0] == '0') {
        base = 8;
        if (text[1] == 'x' || text[1] == 'X')
            base = 16, text += 2;
        if (base == 16 && !*text)
            valid = false;
    }
    for (; *text; text++) {
        unsigned digit = 0;
        if (*text >= '0' && *text <= '9') {
            digit = static_cast<unsigned>(*text - '0');
        } else if (*text >= 'a' && *text <= 'f') {
            digit = static_cast<unsigned>(*text - 'a' + 10);
        } else if (*text >= 'A' && *text <= 'F') {
            digit = static_cast<unsigned>(*text - 'A' + 10);
        } else {
            digit = base;
        }
        if (digit >= base || payload > (UINT64_MAX - digit) / base) {
            valid = false;
            break;
        }
        payload = payload * base + digit;
    }
    if (!valid)
        return false;
    payload &= ((static_cast<F128U>(1) << (p - 1)) - 1);
    if (signaling) {
        if (!payload)
            payload = static_cast<F128U>(1) << (p - 2);
    } else
        payload |= static_cast<F128U>(1) << (p - 1);
    *bits = static_cast<F128U>(0x7fff) << 112 | payload << (112 - p);
    return true;
}

F128_UNUSED static bool softfloat_is_nan(F128U u)
{
    return (u << 1) > (static_cast<F128U>(0x7fff) << 113);
}
F128_UNUSED static bool softfloat_is_infinity(F128U u)
{
    return (u << 1) == (static_cast<F128U>(0x7fff) << 113);
}
F128_UNUSED static bool softfloat_is_nonzero(F128U u)
{
    return (u << 1) != 0;
} /* NaN counts as true, as in C */
F128_UNUSED static F128U softfloat_quiet_nan()
{
    return static_cast<F128U>(0x7fff8) << 108;
}

/* Exact NaN storage, without a floating conversion that would quiet it.
 * The payload is left-aligned in binary128, including the quiet bit. */
F128_UNUSED static uint64_t softfloat_nan_storage(F128U q, int p, int eb)
{
    return static_cast<uint64_t>(q >> 127) << (p + eb) |
           ((UINT64_C(1) << eb) - 1) << p |
           static_cast<uint64_t>((q & Q_M112) >> (112 - p));
}

/* sign, biased exponent and significand m, any width, whose value is
   m * 2^(e - bias - p - 3); rounds to nearest even with m's low bit sticky */
F128_UNUSED static F128U softfloat_round_to_integral(int s, int e, F128U m,
                                                     int p, int emax)
{
    int eb = 0;
    if (emax == 0x7fff) {
        eb = 15;
    } else if (emax == 0x7ff) {
        eb = 11;
    } else if (emax == 0x1f) {
        eb = 5;
    } else {
        eb = 8;
    }
    unsigned g = 0;

    if (!m)
        return static_cast<F128U>(s) << (p + eb);
    while (m >> (p + 4)) {
        m = (m >> 1) | (m & 1);
        e++;
    }
    while (!(m >> (p + 3))) {
        m <<= 1;
        e--;
    }
    if (e >= emax)
        return static_cast<F128U>(s) << (p + eb) | static_cast<F128U>(emax)
                                                       << p;
    if (e <= 0) {
        int sh = 1 - e;

        if (sh > p + 4) {
            m = 1;
        } else {
            m = (m >> sh) | ((m & ((static_cast<F128U>(1) << sh) - 1)) != 0);
        }
        e = 0;
    }
    g = static_cast<unsigned>(m & 7);
    m >>= 3;
    if (g > 4 || (g == 4 && (m & 1)))
        m++;
    if (m >> (p + 1)) {
        m >>= 1;
        e++;
    } else if (!e && (m >> p)) {
        e = 1; /* a subnormal rounded up to the smallest normal */
    }
    if (e >= emax)
        m = 0, e = emax;
    else if (e)
        m &= (static_cast<F128U>(1) << p) - 1;
    return static_cast<F128U>(s) << (p + eb) | static_cast<F128U>(e) << p | m;
}

#define VSOFTFLOAT_X87_80                                                      \
    63 /* x87 extended: 63 fraction bits after the explicit integer bit */

/* vsoftfloat_round_to_integral for binary128's exponent at p fraction bits (112 or VSOFTFLOAT_X87_80), in
   binary128's layout; the value is m * 2^(e - 16383 - 115) as for p 112 */
F128_UNUSED static F128U softfloat_round_with_precision(int s, int e, F128U m,
                                                        int p)
{
    F128U r = 0;

    if (p == 112)
        return common::softfloat_round_to_integral(s, e, m, 112, 0x7fff);
    r = common::softfloat_round_to_integral(s, e - (112 - p), m, p, 0x7fff);
    return (r >> (p + 15)) << 127 | ((r >> p) & 0x7fff) << 112 |
           (r & ((static_cast<F128U>(1) << p) - 1)) << (112 - p);
}

/* exponent (subnormals: 1) and significand with the implicit bit at 112 */
F128_UNUSED static void softfloat_unpack(F128U u, int *s, int *e, F128U *m)
{
    *s = static_cast<int>(u >> 127);
    *e = static_cast<int>(u >> 112) & 0x7fff;
    *m = u & Q_M112;
    if (*e)
        *m |= static_cast<F128U>(1) << 112;
    else
        *e = 1;
}

F128_UNUSED static void softfloat_normalize(int *e, F128U *m)
{
    while (*m && !(*m >> 112)) {
        *m <<= 1;
        --*e;
    }
}

F128_UNUSED static F128U softfloat_add_with_precision(F128U a, F128U b, int p)
{
    int sa = 0, ea = 0, sb = 0, eb = 0, d = 0;
    F128U ma = 0, mb = 0, m = 0;

    if (common::softfloat_is_nan(a) || common::softfloat_is_nan(b))
        return common::softfloat_quiet_nan();
    if (common::softfloat_is_infinity(a)) {
        if (common::softfloat_is_infinity(b) && (a ^ b) >> 127) {
            return common::softfloat_quiet_nan();
        }
        return a;
    }
    if (common::softfloat_is_infinity(b))
        return b;
    common::softfloat_unpack(a, &sa, &ea, &ma);
    common::softfloat_unpack(b, &sb, &eb, &mb);
    if (!ma && !mb)
        return static_cast<F128U>(sa & sb) << 127;
    ma <<= 3, mb <<= 3;
    if (ea < eb || (ea == eb && ma < mb)) {
        F128U t = ma;
        int ti = ea;

        ma = mb, mb = t, ea = eb, eb = ti;
        ti = sa, sa = sb, sb = ti;
    }
    d = ea - eb;
    if (d > 120)
        mb = mb != 0;
    else if (d)
        mb = (mb >> d) | ((mb & ((static_cast<F128U>(1) << d) - 1)) != 0);
    if (sa == sb) {
        m = ma + mb;
    } else {
        m = ma - mb;
    }
    if (!m)
        return 0;
    return common::softfloat_round_with_precision(sa, ea, m, p);
}

F128_UNUSED static F128U softfloat_add(F128U a, F128U b)
{
    return common::softfloat_add_with_precision(a, b, 112);
}
F128_UNUSED static F128U softfloat_subtract(F128U a, F128U b)
{
    return common::softfloat_add_with_precision(a, b ^ Q_SIGN, 112);
}
F128_UNUSED static F128U softfloat_subtract_with_precision(F128U a, F128U b,
                                                           int p)
{
    return common::softfloat_add_with_precision(a, b ^ Q_SIGN, p);
}

F128_UNUSED static F128U softfloat_multiply_with_precision(F128U a, F128U b,
                                                           int p)
{
    F128U ma = 0, mb = 0, p00 = 0, p01 = 0, p10 = 0, p11 = 0, mid = 0, lo = 0,
          hi = 0;
    int sa = 0, ea = 0, sb = 0, eb = 0, s = static_cast<int>((a ^ b) >> 127);
    uint64_t a0 = 0, a1 = 0, b0 = 0, b1 = 0;

    if (common::softfloat_is_nan(a) || common::softfloat_is_nan(b))
        return common::softfloat_quiet_nan();
    common::softfloat_unpack(a, &sa, &ea, &ma);
    common::softfloat_unpack(b, &sb, &eb, &mb);
    if (common::softfloat_is_infinity(a) || common::softfloat_is_infinity(b)) {
        if ((!ma || !mb)) {
            return common::softfloat_quiet_nan();
        }
        return static_cast<F128U>(s) << 127 | static_cast<F128U>(0x7fff) << 112;
    }
    if (!ma || !mb)
        return static_cast<F128U>(s) << 127;
    common::softfloat_normalize(&ea, &ma);
    common::softfloat_normalize(&eb, &mb);
    a0 = static_cast<uint64_t>(ma), a1 = static_cast<uint64_t>(ma >> 64);
    b0 = static_cast<uint64_t>(mb), b1 = static_cast<uint64_t>(mb >> 64);
    p00 = static_cast<F128U>(a0) * b0, p01 = static_cast<F128U>(a0) * b1,
    p10 = static_cast<F128U>(a1) * b0, p11 = static_cast<F128U>(a1) * b1;
    mid = p01 + p10;
    hi = p11 + (mid >> 64) + (static_cast<F128U>(mid < p01) << 64);
    lo = p00 + (mid << 64);
    hi += lo < p00;
    /* the product's leading bit is at 224 or 225: keep 116 bits and a sticky one */
    lo = (hi << 19) | (lo >> 109) |
         ((lo & ((static_cast<F128U>(1) << 109) - 1)) != 0);
    return common::softfloat_round_with_precision(s, ea + eb - 16383, lo, p);
}

F128_UNUSED static F128U softfloat_multiply(F128U a, F128U b)
{
    return common::softfloat_multiply_with_precision(a, b, 112);
}

F128_UNUSED static F128U softfloat_divide_with_precision(F128U a, F128U b,
                                                         int p)
{
    F128U ma = 0, mb = 0, q = 0;
    int sa = 0, ea = 0, sb = 0, eb = 0, s = static_cast<int>((a ^ b) >> 127),
        e = 0;

    if (common::softfloat_is_nan(a) || common::softfloat_is_nan(b))
        return common::softfloat_quiet_nan();
    common::softfloat_unpack(a, &sa, &ea, &ma);
    common::softfloat_unpack(b, &sb, &eb, &mb);
    if (common::softfloat_is_infinity(a)) {
        if (common::softfloat_is_infinity(b)) {
            return common::softfloat_quiet_nan();
        }
        return static_cast<F128U>(s) << 127 | static_cast<F128U>(0x7fff) << 112;
    }
    if (common::softfloat_is_infinity(b))
        return static_cast<F128U>(s) << 127;
    if (!mb) {
        if (!ma) {
            return common::softfloat_quiet_nan();
        }
        return static_cast<F128U>(s) << 127 | static_cast<F128U>(0x7fff) << 112;
    }
    if (!ma)
        return static_cast<F128U>(s) << 127;
    common::softfloat_normalize(&ea, &ma);
    common::softfloat_normalize(&eb, &mb);
    e = ea - eb + 16383;
    if (ma < mb) {
        ma <<= 1;
        e--;
    }
    for (int i = 0; i < 116; i++) {
        q <<= 1;
        if (ma >= mb) {
            ma -= mb;
            q |= 1;
        }
        ma <<= 1;
    }
    return common::softfloat_round_with_precision(s, e, q | (ma != 0), p);
}

F128_UNUSED static F128U softfloat_divide(F128U a, F128U b)
{
    return common::softfloat_divide_with_precision(a, b, 112);
}

/* -1, 0, 1; 2 when unordered */
F128_UNUSED static int softfloat_compare(F128U a, F128U b)
{
    if (common::softfloat_is_nan(a) || common::softfloat_is_nan(b))
        return 2;
    if (!((a | b) << 1))
        return 0;
    if ((a >> 127) != (b >> 127)) {
        if (a >> 127) {
            return -1;
        }
        return 1;
    }
    if (a == b)
        return 0;
    if ((static_cast<int>(a < b) ^ static_cast<int>(a >> 127))) {
        return -1;
    }
    return 1;
}

/* exact */
F128_UNUSED static F128U softfloat_of_double(double d)
{
    uint64_t u = 0;
    int s = 0, e = 0;
    F128U m = 0;

    memcpy(&u, &d, 8);
    s = static_cast<int>(u >> 63), e = static_cast<int>(u >> 52) & 0x7ff,
    m = u & ((1ull << 52) - 1);
    if (e == 0x7ff)
        return static_cast<F128U>(s) << 127 |
               static_cast<F128U>(0x7fff) << 112 | m << 60 |
               (m ? static_cast<F128U>(1) << 111 : 0);
    if (!e) {
        if (!m)
            return static_cast<F128U>(s) << 127;
        e = 1;
        while (!(m >> 52)) {
            m <<= 1;
            e--;
        }
        m &= (1ull << 52) - 1;
    }
    return static_cast<F128U>(s) << 127 |
           static_cast<F128U>(e - 1023 + 16383) << 112 | m << 60;
}

/* rounded to binary64 (p 52) or binary32 (p 23): the bits */
F128_UNUSED static uint64_t softfloat_truncate(F128U a, int p, int emax,
                                               int bias)
{
    int s = 0, e = 0, eb = emax == 0x7ff ? 11 : emax == 0x1f ? 5 : 8;
    F128U m = 0;

    common::softfloat_unpack(a, &s, &e, &m);
    if (common::softfloat_is_nan(a))
        return static_cast<uint64_t>(static_cast<F128U>(s) << (p + eb) |
                                     static_cast<F128U>(emax) << p |
                                     static_cast<F128U>(1) << (p - 1));
    if (common::softfloat_is_infinity(a))
        return static_cast<uint64_t>(static_cast<F128U>(s) << (p + eb) |
                                     static_cast<F128U>(emax) << p);
    if (!m)
        return static_cast<uint64_t>(static_cast<F128U>(s) << (p + eb));
    common::softfloat_normalize(&e, &m);
    m = (m >> (109 - p)) |
        ((m & ((static_cast<F128U>(1) << (109 - p)) - 1)) != 0);
    return static_cast<uint64_t>(
        common::softfloat_round_to_integral(s, e - 16383 + bias, m, p, emax));
}

/* bfloat16 storage: float's exponent, seven fraction bits. */
F128_UNUSED static uint16_t softfloat_to_bfloat16(F128U a)
{
    return static_cast<uint16_t>(common::softfloat_truncate(a, 7, 0xff, 127));
}
F128_UNUSED static double bf_to_d(uint16_t h)
{
    uint32_t u = static_cast<uint32_t>(h) << 16;
    float f = 0.0;
    memcpy(&f, &u, 4);
    return static_cast<double>(f);
}

/* IEEE binary16 storage, independent of host half support. */
F128_UNUSED static uint16_t softfloat_to_half(F128U a)
{
    return static_cast<uint16_t>(common::softfloat_truncate(a, 10, 0x1f, 15));
}

F128_UNUSED static double h_to_d(uint16_t h)
{
    uint64_t sign = static_cast<uint64_t>(h >> 15) << 63, m = h & 1023,
             bits = 0;
    int ex = (h >> 10) & 31;
    double d = 0.0;

    if (ex == 31)
        bits = sign | static_cast<uint64_t>(0x7ff) << 52 | m << 42;
    else if (!ex && !m)
        bits = sign;
    else {
        if (!ex) {
            ex = 1;
            while (!(m & 1024))
                m <<= 1, ex--;
            m &= 1023;
        }
        bits = sign | static_cast<uint64_t>(ex - 15 + 1023) << 52 | m << 42;
    }
    memcpy(&d, &bits, 8);
    return d;
}

F128_UNUSED static double softfloat_to_double(F128U a)
{
    uint64_t u = common::softfloat_truncate(a, 52, 0x7ff, 1023);
    double d = 0.0;

    memcpy(&d, &u, 8);
    return d;
}

/* a float or double as a double's bits (a value model that keeps both so),
   a NaN's payload and whether it signals with it: a conversion of the host's
   or softfloat_of_double would quiet it */
F128_UNUSED static F128U softfloat_of_kept(uint64_t u)
{
    if ((u << 1) > 0xffe0000000000000u)
        return static_cast<F128U>(u >> 63) << 127 |
               static_cast<F128U>(0x7fff) << 112 |
               static_cast<F128U>(u & 0xfffffffffffffu) << 60;
    double d = 0.0;
    memcpy(&d, &u, 8);
    return common::softfloat_of_double(d);
}

/* (a NaN's payload beyond a double's is cut) */
F128_UNUSED static uint64_t softfloat_to_kept(F128U a)
{
    if (common::softfloat_is_nan(a))
        return static_cast<uint64_t>(a >> 127) << 63 |
               static_cast<uint64_t>(0x7ff) << 52 |
               (static_cast<uint64_t>(a >> 60) & 0xfffffffffffffu);
    return common::softfloat_truncate(a, 52, 0x7ff, 1023);
}

/* a float's 32 bits from the double it is kept as, and back */
F128_UNUSED static uint32_t float_of_kept(uint64_t u)
{
    if ((u << 1) > 0xffe0000000000000u)
        return static_cast<uint32_t>(u >> 63) << 31 | 0x7f800000u |
               (static_cast<uint32_t>(u >> 29) & 0x7fffffu);
    double d = 0.0;
    memcpy(&d, &u, 8);
    auto f = static_cast<float>(d);
    uint32_t bits = 0;
    memcpy(&bits, &f, 4);
    return bits;
}

F128_UNUSED static uint64_t kept_of_float(uint32_t bits)
{
    if ((bits << 1) > 0xff000000u)
        return static_cast<uint64_t>(bits >> 31) << 63 |
               static_cast<uint64_t>(0x7ff) << 52 |
               static_cast<uint64_t>(bits & 0x7fffffu) << 29;
    float f = 0.0;
    memcpy(&f, &bits, 4);
    double d = f;
    uint64_t u = 0;
    memcpy(&u, &d, 8);
    return u;
}

F128_UNUSED static float softfloat_to_float(F128U a)
{
    auto u =
        static_cast<uint32_t>(common::softfloat_truncate(a, 23, 0xff, 127));
    float f = 0.0;

    memcpy(&f, &u, 4);
    return f;
}

/* an integer, signed or not, rounded */
F128_UNUSED static F128U softfloat_of_integer_with_precision(F128I v, bool sgn,
                                                             int p)
{
    bool neg = sgn && v < 0;

    common::F128U selected = 0;
    if (neg) {
        selected = -static_cast<F128U>(v);
    } else {
        selected = static_cast<F128U>(v);
    }
    return common::softfloat_round_with_precision(neg, 16383 + 115, selected,
                                                  p);
}

F128_UNUSED static F128U softfloat_of_integer(F128I v, bool sgn)
{
    return common::softfloat_of_integer_with_precision(v, sgn, 112);
}

/* a value rounded to p fraction bits (binary128 to x87 extended); NaN and
   infinity stay, a NaN's payload is cut */
F128_UNUSED static F128U softfloat_to_precision(F128U a, int p)
{
    int s = 0, e = 0;
    F128U m = 0;

    if (p == 112 || common::softfloat_is_infinity(a) ||
        !common::softfloat_is_nonzero(a))
        return a;
    if (common::softfloat_is_nan(a))
        return a & ~((static_cast<F128U>(1) << (112 - p)) - 1);
    common::softfloat_unpack(a, &s, &e, &m);
    return common::softfloat_round_with_precision(s, e, m << 3, p);
}

/* the 10 bytes of an x87 extended value held as above (little endian:
   64-bit significand with its explicit integer bit, then sign and exponent) */
F128_UNUSED static void softfloat_to_x87(F128U a, uint8_t *out)
{
    unsigned e = static_cast<unsigned>(a >> 112) & 0x7fff;
    uint64_t m = static_cast<uint64_t>(a >> 49) & ((1ull << 63) - 1);
    unsigned se = static_cast<unsigned>(a >> 127) << 15 | e;

    if (e)
        m |= 1ull << 63; /* normal, infinity and NaN: the integer bit set */
    for (int i = 0; i < 8; i++)
        out[i] = static_cast<uint8_t>(m >> (8 * i));
    out[8] = static_cast<uint8_t>(se), out[9] = static_cast<uint8_t>(se >> 8);
}

/* softfloat_to_x87's inverse: the ten bytes as the value held here */
F128_UNUSED static F128U softfloat_of_x87(const uint8_t *in)
{
    uint64_t m = 0;
    for (int i = 0; i < 8; i++)
        m |= static_cast<uint64_t>(in[i]) << (8 * i);
    unsigned se = in[8] | static_cast<unsigned>(in[9]) << 8;
    return static_cast<F128U>(se) << 112 |
           static_cast<F128U>(m & ((1ull << 63) - 1)) << 49;
}

/* truncated toward zero to a bits-wide integer, saturating out of range
   and 0 for NaN (clang's folding of the undefined cases) */
F128_UNUSED static F128I softfloat_to_integer_saturating(F128U a, int bits,
                                                         bool sgn)
{
    int s = 0, e = 0;
    F128U m = 0, max = bits == 128 ? ~static_cast<F128U>(0)
                                   : (static_cast<F128U>(1) << bits) - 1;

    common::softfloat_unpack(a, &s, &e, &m);
    if (common::softfloat_is_nan(a) || e < 16383)
        return 0;
    e -= 16383;
    if (sgn)
        max >>= 1;
    if (s && !sgn)
        return 0;
    if (e >= bits) {
        if (s) {
            return -static_cast<F128I>(max) - 1;
        }
        return static_cast<F128I>(max);
    }
    if (e >= 112) {
        m = m << (e - 112);
    } else {
        m = m >> (112 - e);
    }
    if (!s && m > max)
        return static_cast<F128I>(max);
    if (s && m > max + 1)
        return -static_cast<F128I>(max) - 1;
    if (s) {
        /* (unsigned negation: m may be 2^127, the minimum) */
        return static_cast<F128I>(static_cast<F128U>(0) - m);
    }
    return static_cast<F128I>(m);
}

/* truncated toward zero, wrapping as the host's conversions do */
F128_UNUSED static F128I softfloat_to_integer_wrapping(F128U a)
{
    int s = 0, e = 0;
    F128U m = 0;

    common::softfloat_unpack(a, &s, &e, &m);
    if (common::softfloat_is_nan(a) || e < 16383)
        return 0;
    e -= 16383;
    if (e >= 128) {
        m = ~static_cast<F128U>(0);
    } else if (e >= 112) {
        m = m << (e - 112);
    } else {
        m = m >> (112 - e);
    }
    if (s) {
        /* (unsigned negation: m may be 2^127, the minimum) */
        return static_cast<F128I>(static_cast<F128U>(0) - m);
    }
    return static_cast<F128I>(m);
}

/* ---- parsing: decimal (exact, with a bignum) and hexadecimal ---- */

struct Qbig {
    uint32_t *w;
    int n, cap;
}; /* little-endian limbs */

F128_UNUSED static void softfloat_big_multiply_small(common::Qbig *b,
                                                     uint32_t mul, uint32_t add)
{
    uint64_t carry = add;

    for (auto &entry : common::vspan(b->w, b->n)) {
        uint64_t t = static_cast<uint64_t>(entry) * mul + carry;

        entry = static_cast<uint32_t>(t);
        carry = t >> 32;
    }
    if (carry)
        b->w[b->n++] = static_cast<uint32_t>(carry);
}

/* b *= 5^k, thirteen factors a pass (5^13 is the largest power in a limb);
   the 2^k of 10^k goes into the exponent instead */
F128_UNUSED static void softfloat_big_multiply_power_of_5(common::Qbig *b,
                                                          long k)
{
    for (; k >= 13; k -= 13)
        common::softfloat_big_multiply_small(b, 1220703125, 0);
    uint32_t rest = 1;
    for (; k > 0; k--)
        rest *= 5;
    common::softfloat_big_multiply_small(b, rest, 0);
}

F128_UNUSED static int softfloat_big_bit_count(const common::Qbig *b)
{
    int n = b->n;

    while (n && !b->w[n - 1])
        n--;
    if (n) {
        return (n - 1) * 32 + 32 - std::countl_zero(b->w[n - 1]);
    }
    return 0;
}

F128_UNUSED static bool softfloat_big_bit(const common::Qbig *b, int i)
{
    return i / 32 < b->n && (b->w[i / 32] >> (i % 32) & 1);
}

/* b <<= k (cap must allow it) */
F128_UNUSED static void softfloat_big_shift_left(common::Qbig *b, int k)
{
    int wsh = k / 32, bsh = k % 32, n = b->n + wsh + 1;

    for (int i = n - 1; i >= 0; i--) {
        uint32_t hi = 0;
        if (i - wsh >= 0 && i - wsh < b->n) {
            hi = b->w[i - wsh];
        } else {
            hi = 0;
        }
        uint32_t lo = 0;
        if (i - wsh - 1 >= 0 && i - wsh - 1 < b->n) {
            lo = b->w[i - wsh - 1];
        } else {
            lo = 0;
        }

        if (bsh) {
            b->w[i] = hi << bsh | lo >> (32 - bsh);
        } else {
            b->w[i] = hi;
        }
    }
    b->n = n;
    while (b->n && !b->w[b->n - 1])
        b->n--;
}

/* r >= d << k ? r -= d << k, true */
F128_UNUSED static bool
softfloat_big_subtract_shifted(common::Qbig *r, const common::Qbig *d, int k)
{
    int wsh = k / 32, bsh = k % 32, n = d->n + wsh + 1;
    int64_t borrow = 0;

    if (common::softfloat_big_bit_count(r) <
        common::softfloat_big_bit_count(d) + k)
        return false;
    /* compare from the top */
    for (int i = (r->n > n ? r->n : n) - 1; i >= 0; i--) {
        uint32_t hi = 0;
        if (i - wsh >= 0 && i - wsh < d->n) {
            hi = d->w[i - wsh];
        } else {
            hi = 0;
        }
        uint32_t lo = 0;
        if (i - wsh - 1 >= 0 && i - wsh - 1 < d->n) {
            lo = d->w[i - wsh - 1];
        } else {
            lo = 0;
        }
        uint32_t dv = bsh ? hi << bsh | lo >> (32 - bsh) : hi,
                 rv = i < r->n ? r->w[i] : 0;

        if (rv != dv) {
            if (rv < dv)
                return false;
            break;
        }
    }
    for (int i = 0; i < r->n; i++) {
        uint32_t hi = 0;
        if (i - wsh >= 0 && i - wsh < d->n) {
            hi = d->w[i - wsh];
        } else {
            hi = 0;
        }
        uint32_t lo = 0;
        if (i - wsh - 1 >= 0 && i - wsh - 1 < d->n) {
            lo = d->w[i - wsh - 1];
        } else {
            lo = 0;
        }
        uint32_t dv = 0;
        if (i < n) {
            if (bsh) {
                dv = hi << bsh | lo >> (32 - bsh);
            } else {
                dv = hi;
            }
        } else {
            dv = 0;
        }
        int64_t t = static_cast<int64_t>(r->w[i]) - dv - borrow;

        borrow = t < 0;
        r->w[i] = static_cast<uint32_t>(t);
    }
    while (r->n && !r->w[r->n - 1])
        r->n--;
    return true;
}

/* the 128 bits of b from bit lo up, and whether any bit below lo is set */
F128_UNUSED static F128U softfloat_big_top_bit(const common::Qbig *b, int lo,
                                               bool *sticky)
{
    F128U m = 0;

    for (int i = 127; i >= 0; i--)
        m = m << 1 | common::softfloat_big_bit(b, lo + i);
    *sticky = false;
    for (int i = 0; i < lo && !*sticky; i++)
        *sticky = common::softfloat_big_bit(b, i);
    return m;
}

/* a decimal or hexadecimal floating constant (no suffix), correctly rounded
   to p fraction bits */
F128_UNUSED static F128U softfloat_parse_with_precision(const char *s, size_t n,
                                                        int p)
{
    size_t i = 0;
    int s0 = 0;

    if (i < n && (s[i] == '+' || s[i] == '-'))
        s0 = s[i++] == '-';
    if (n - i > 1 && s[i] == '0' && (s[i + 1] | 32) == 'x') {
        F128U m = 0;
        long be = 0, ex = 0;
        bool sticky = false, frac = false, eneg = false;

        for (i += 2; i < n; i++) {
            int d = 0;

            if (s[i] == '.') {
                frac = true;
                continue;
            }
            if (s[i] >= '0' && s[i] <= '9')
                d = s[i] - '0';
            else if ((s[i] | 32) >= 'a' && (s[i] | 32) <= 'f')
                d = (s[i] | 32) - 'a' + 10;
            else
                break;
            if (!(m >> 120)) {
                m = m << 4 | static_cast<unsigned>(d);
                if (frac)
                    be -= 4;
            } else {
                sticky |= d != 0;
                if (!frac)
                    be += 4;
            }
        }
        if (i < n && (s[i] | 32) == 'p') {
            i++;
            if (i < n && (s[i] == '+' || s[i] == '-'))
                eneg = s[i++] == '-';
            for (; i < n && s[i] >= '0' && s[i] <= '9'; i++)
                if (ex < 100000)
                    ex = ex * 10 + (s[i] - '0');
        }
        if (eneg) {
            be += -ex;
        } else {
            be += ex;
        }
        if (!m)
            return static_cast<F128U>(s0) << 127;
        be = std::min<long>(be, 40000);
        be = std::max<long>(be, -40000);
        if (sticky) { /* keep the sticky bit below the 116 that are rounded */
            m = m >> 1 | 1;
            be++;
        }
        return common::softfloat_round_with_precision(
            s0, static_cast<int>(16383 + 115 + be), m, p);
    }
    {
        /* digits D and exponent E: value D * 10^E */
        long e10 = 0, ex = 0, nd = 0;
        bool eneg = false, frac = false;
        size_t st = i, en = 0;
        common::Qbig b, d;
        F128U m = 0, res = 0;
        int k = 0;
        bool sticky = false;

        for (en = i; en < n && ((s[en] >= '0' && s[en] <= '9') || s[en] == '.');
             en++)
            if (s[en] != '.')
                nd++;
        i = en;
        if (i < n && (s[i] | 32) == 'e') {
            i++;
            if (i < n && (s[i] == '+' || s[i] == '-'))
                eneg = s[i++] == '-';
            for (; i < n && s[i] >= '0' && s[i] <= '9'; i++)
                if (ex < 100000)
                    ex = ex * 10 + (s[i] - '0');
        }
        /* limbs: the digits, 10^|E| and the shift below, with room */
        b.cap = static_cast<int>(nd / 9 + 2 + (5000 + 40000 / 9) / 9 * 2 + 600);
        b.w = static_cast<uint32_t *>(calloc(static_cast<size_t>(b.cap), 4));
        if (!b.w)
            common::out_of_memory();
        b.n = 0;
        /* nine digits a pass */
        uint32_t chunk = 0, scale = 1;
        for (size_t j = st; j < en; j++) {
            if (s[j] == '.') {
                frac = true;
                continue;
            }
            if (frac)
                e10--;
            chunk = chunk * 10 + static_cast<uint32_t>(s[j] - '0');
            scale *= 10;
            if (scale == 1000000000) {
                common::softfloat_big_multiply_small(&b, scale, chunk);
                chunk = 0, scale = 1;
            }
        }
        common::softfloat_big_multiply_small(&b, scale, chunk);
        if (eneg) {
            e10 += -ex;
        } else {
            e10 += ex;
        }
        if (!common::softfloat_big_bit_count(&b)) {
            free(b.w);
            return static_cast<F128U>(s0) << 127;
        }
        /* out of range either way: the value has fewer than nd + E digits before the point */
        if (nd + e10 > 4934 + 1) {
            free(b.w);
            return static_cast<F128U>(s0) << 127 | static_cast<F128U>(0x7fff)
                                                       << 112;
        }
        if (nd + e10 < -4967 - 1) {
            free(b.w);
            return static_cast<F128U>(s0) << 127;
        }
        if (e10 >= 0) {
            int bits = 0;

            b.w = static_cast<uint32_t *>(
                realloc(b.w, static_cast<size_t>(b.cap + e10 / 9 + 4) * 4));
            if (!b.w)
                common::out_of_memory();
            b.cap += static_cast<int>(e10 / 9 + 4);
            common::softfloat_big_multiply_power_of_5(&b, e10);
            bits = common::softfloat_big_bit_count(&b);
            if (bits > 128) {
                k = bits - 128;
            } else {
                k = 0;
            }
            m = common::softfloat_big_top_bit(&b, k, &sticky);
            free(b.w);
            if (sticky) /* 128 bits leave 12 below the rounding point: room for a sticky one */
                m |= 1;
            return common::softfloat_round_with_precision(
                s0, 16383 + 115 + k + static_cast<int>(e10), m, p);
        }
        /* D / 5^-E, times 2^E: shift D so that the quotient has 120 bits */
        d.cap = static_cast<int>(-e10 / 9 + 8);
        d.w = static_cast<uint32_t *>(calloc(static_cast<size_t>(d.cap), 4));
        if (!d.w)
            common::out_of_memory();
        d.w[0] = 1, d.n = 1;
        common::softfloat_big_multiply_power_of_5(&d, -e10);
        k = common::softfloat_big_bit_count(&d) -
            common::softfloat_big_bit_count(&b) + 120;
        if (k < 0) { /* D is the longer one: shift 5^-E up instead */
            d.w = static_cast<uint32_t *>(
                realloc(d.w, static_cast<size_t>(d.n + -k / 32 + 4) * 4));
            if (!d.w)
                common::out_of_memory();
            d.cap = d.n + -k / 32 + 4;
            common::softfloat_big_shift_left(&d, -k);
        } else {
            if (b.cap < b.n + k / 32 + 2) {
                b.w = static_cast<uint32_t *>(
                    realloc(b.w, static_cast<size_t>(b.n + k / 32 + 4) * 4));
                if (!b.w)
                    common::out_of_memory();
                b.cap = b.n + k / 32 + 4;
            }
            common::softfloat_big_shift_left(&b, k);
        }
        m = 0;
        for (int j = common::softfloat_big_bit_count(&b) -
                     common::softfloat_big_bit_count(&d);
             j >= 0; j--)
            if (common::softfloat_big_subtract_shifted(&b, &d, j))
                m |= static_cast<F128U>(1) << j;
        res = common::softfloat_round_with_precision(
            s0, 16383 + 115 - k + static_cast<int>(e10),
            m | (common::softfloat_big_bit_count(&b) != 0), p);
        free(b.w);
        free(d.w);
        return res;
    }
}

F128_UNUSED static F128U softfloat_parse(const char *s, size_t n)
{
    return common::softfloat_parse_with_precision(s, n, 112);
}

#undef f128_u
#undef f128_i

} // namespace common
#endif
