/* cxx-run-requires: cpu=x86_64, os!=windows, feature=avx512bw */
/* cxx-run-flags: -march=x86-64-v4 */
/* Vectors of several widths and lanes chosen by a mask: the builtins that are one instruction
   (arch/x64/codegen/simd.cpp, x64_mixed_builtins), and the blend by a mask register that the
   x86-operators row makes a choice by a vector's bits.  A blend by a mask of lanes that are not
   all ones or zero must stay one of whole lanes. */
#include <immintrin.h>
extern "C" int printf(const char *, ...);
static int bad;
#define CHECK(x)                                                                                  \
    do {                                                                                          \
        if (!(x)) {                                                                               \
            printf("line %d: %s\n", __LINE__, #x);                                                \
            bad++;                                                                                \
        }                                                                                         \
    } while (0)
typedef int I16 __attribute__((vector_size(64)));
typedef unsigned U16 __attribute__((vector_size(64)));
typedef float F16 __attribute__((vector_size(64)));
typedef unsigned U4 __attribute__((vector_size(16)));
typedef unsigned U8 __attribute__((vector_size(32)));
typedef double D4 __attribute__((vector_size(32)));
typedef double D8 __attribute__((vector_size(64)));
typedef float F8 __attribute__((vector_size(32)));

/* lanes from a compare, their sign tested */
__attribute__((noinline)) F16 by_compare(F16 x, F16 y, F16 a, F16 b)
{
    I16 c = x < y;
    __mmask16 m = _mm512_test_epi32_mask((__m512i)c, _mm512_set1_epi32((int)0x80000000));
    return (F16)_mm512_mask_blend_ps(m, (__m512)b, (__m512)a);
}
/* ... where they are zero */
__attribute__((noinline)) F16 by_not_compare(F16 x, F16 y, F16 a, F16 b)
{
    I16 c = x < y;
    __mmask16 m = _mm512_testn_epi32_mask((__m512i)c, (__m512i)c);
    return (F16)_mm512_mask_blend_ps(m, (__m512)b, (__m512)a);
}
/* never: any number, not zero */
__attribute__((noinline)) I16 by_number(I16 x, I16 a, I16 b)
{
    __mmask16 m = _mm512_test_epi32_mask((__m512i)x, (__m512i)x);
    return (I16)_mm512_mask_blend_epi32(m, (__m512i)b, (__m512i)a);
}
/* never: the bits of a compare that a mask leaves are not all lanes' */
__attribute__((noinline)) I16 by_part(I16 x, I16 y, I16 a, I16 b)
{
    I16 c = x > y;
    __mmask16 m = _mm512_test_epi32_mask((__m512i)c, _mm512_set1_epi64(0xff));
    return (I16)_mm512_mask_blend_epi32(m, (__m512i)b, (__m512i)a);
}
/* never: a compare with another number */
__attribute__((noinline)) I16 by_equal(I16 x, I16 y, I16 a, I16 b)
{
    I16 c = x > y;
    __mmask16 m = _mm512_cmpeq_epi32_mask((__m512i)c, _mm512_set1_epi32(1));
    return (I16)_mm512_mask_blend_epi32(m, (__m512i)b, (__m512i)a);
}
/* both of two compares, and one not the other */
__attribute__((noinline)) I16 by_both(I16 x, I16 y, I16 a, I16 b)
{
    I16 c = (x > y) & (y > a), d = (x > y) ^ (y > b);
    __mmask16 m = _mm512_test_epi32_mask((__m512i)c, (__m512i)c);
    __mmask16 n = _mm512_test_epi32_mask((__m512i)d, (__m512i)d);
    return (I16)_mm512_mask_blend_epi32(m, (__m512i)b, (__m512i)a) +
           (I16)_mm512_mask_blend_epi32(n, (__m512i)x, (__m512i)y);
}
/* lanes not zero, as lanes again */
__attribute__((noinline)) I16 again(I16 x, I16 y)
{
    I16 c = x > y;
    return (c != 0) + (x != 0);
}
template <int P> __attribute__((noinline)) unsigned unsigned_mask(U16 x, U16 y)
{
    return _mm512_cmp_epu32_mask((__m512i)x, (__m512i)y, P);
}
template <int P> __attribute__((noinline)) unsigned signed_mask(I16 x, I16 y)
{
    return _mm512_cmp_epi32_mask((__m512i)x, (__m512i)y, P);
}
template <int P> static bool holds(long long x, long long y)
{
    return P == 0 ? x == y : P == 1 ? x < y : P == 2 ? x <= y : P == 4 ? x != y : P == 5 ? x >= y : x > y;
}
template <int P> static void masks(I16 x, I16 y)
{
    unsigned u = unsigned_mask<P>((U16)x, (U16)y), s = signed_mask<P>(x, y);
    CHECK(u < 65536 && s < 65536);
    for (int i = 0; i < 16; i++) {
        CHECK((u >> i & 1) == holds<P>((unsigned)x[i], (unsigned)y[i]));
        CHECK((s >> i & 1) == holds<P>(x[i], y[i]));
    }
}
__attribute__((noinline)) __m128i part(__m256i v, int which)
{
    return which ? _mm256_extractf128_si256(v, 1) : _mm256_extracti128_si256(v, 0);
}
__attribute__((noinline)) __m256i half(__m512i v, int which)
{
    return which ? _mm512_extracti64x4_epi64(v, 1) : _mm512_extracti64x4_epi64(v, 0);
}
__attribute__((noinline)) __m512i quarters(__m512i v, __m128i a, __m128i b, __m256i c)
{
    __m512 t = _mm512_insertf32x4((__m512)v, (__m128)a, 1);
    t = _mm512_insertf32x4(t, (__m128)b, 0);
    return _mm512_inserti64x4((__m512i)t, c, 1);
}
__attribute__((noinline)) __m256i halves(__m256i v, __m128i a)
{
    return _mm256_insertf128_si256(v, a, 1);
}
__attribute__((noinline)) D4 to_double(U4 v)
{
    return __builtin_convertvector(v, D4);
}
__attribute__((noinline)) D8 to_doubles(U8 v)
{
    return __builtin_convertvector(v, D8);
}
__attribute__((noinline)) F8 to_float(U8 v)
{
    return __builtin_convertvector(v, F8);
}
__attribute__((noinline)) U8 from_float(F8 v)
{
    return __builtin_convertvector(v, U8);
}
__attribute__((noinline)) U4 from_double(D4 v)
{
    return __builtin_convertvector(v, U4);
}
/* a sum of products whose factors are used again or not, whichever register each is in */
__attribute__((noinline)) __m512 sums(__m512 a, __m512 b, __m512 c, __m512 d, const __m512 *p)
{
    __m512 r = _mm512_fmadd_ps(a, b, c);
    __m512 s = _mm512_fmadd_ps(r, a, d);
    __m512 t = _mm512_fmadd_ps(s, _mm512_loadu_ps(p), r);
    __m512 u = _mm512_fmadd_ps(t, t, a);
    return _mm512_sub_ps(_mm512_fmadd_ps(b, u, t), c);
}
__attribute__((noinline)) __m512 pick(const float *p, __m512i at)
{
    return _mm512_i32gather_ps(at, p, 4);
}
__attribute__((noinline)) __m512i pick_wide(const long long *p, __m256i at)
{
    return _mm512_i32gather_epi64(at, p, 8);
}

int main()
{
    static const unsigned hard[16] = {0,          1,          2,     0x7fffffff, 0x80000000, 0x80000001,
                                      0xffffffff, 0xfffffffe, 0xff,  0x100,      0x00ff0000, 5,
                                      7,          0xffff,     65536, 0x40000000};
    I16 x, y, a, b;
    F16 fx, fy, fa, fb;
    for (int turn = 0; turn < 16; turn++) {
        for (int i = 0; i < 16; i++) {
            x[i] = (int)hard[i];
            y[i] = (int)hard[(i + turn) % 16];
            a[i] = 100 + i;
            b[i] = -100 - i;
            fx[i] = (float)x[i];
            fy[i] = (float)y[i];
            fa[i] = (float)a[i];
            fb[i] = (float)b[i];
        }
        F16 r = by_compare(fx, fy, fa, fb), s = by_not_compare(fx, fy, fa, fb);
        I16 n = by_number(x, a, b), p = by_part(x, y, a, b), q = by_equal(x, y, a, b),
            t = by_both(x, y, a, b), g = again(x, y);
        for (int i = 0; i < 16; i++) {
            CHECK(r[i] == (fx[i] < fy[i] ? fa[i] : fb[i]));
            CHECK(s[i] == (fx[i] < fy[i] ? fb[i] : fa[i]));
            CHECK(n[i] == (x[i] ? a[i] : b[i]));
            CHECK(p[i] == (x[i] > y[i] && !(i & 1) ? a[i] : b[i]));
            CHECK(q[i] == b[i]);
            CHECK((unsigned)t[i] == (unsigned)(x[i] > y[i] && y[i] > a[i] ? a[i] : b[i]) +
                                        (unsigned)((x[i] > y[i]) != (y[i] > b[i]) ? y[i] : x[i]));
            CHECK(g[i] == -(x[i] > y[i]) - (x[i] != 0));
        }
        masks<0>(x, y);
        masks<1>(x, y);
        masks<2>(x, y);
        masks<4>(x, y);
        masks<5>(x, y);
        masks<6>(x, y);
    }
    union {
        __m512i z;
        __m256i h[2];
        __m128i q[4];
        long long l[8];
    } v, w;
    for (int i = 0; i < 8; i++)
        v.l[i] = i * 0x0101010101010101LL;
    for (int i = 0; i < 2; i++) {
        w.h[0] = half(v.z, i);
        CHECK(w.l[0] == v.l[4 * i] && w.l[3] == v.l[4 * i + 3]);
        w.q[0] = part(v.h[1], i);
        CHECK(w.l[0] == v.l[4 + 2 * i] && w.l[1] == v.l[5 + 2 * i]);
    }
    w.z = quarters(v.z, v.q[3], v.q[2], v.h[0]);
    CHECK(w.l[0] == v.l[4] && w.l[1] == v.l[5] && w.l[2] == v.l[6] && w.l[3] == v.l[7] &&
          w.l[4] == v.l[0] && w.l[7] == v.l[3]);
    w.h[0] = halves(v.h[0], v.q[3]);
    CHECK(w.l[0] == v.l[0] && w.l[1] == v.l[1] && w.l[2] == v.l[6] && w.l[3] == v.l[7]);
    U8 u;
    for (int i = 0; i < 8; i++)
        u[i] = hard[i];
    F8 f = to_float(u);
    D8 d = to_doubles(u);
    F8 floats = {0, 1.9f, 2147483648.0f, 4294967040.0f, 3e9f, 0.5f, 77, 65536};
    U8 back = from_float(floats);
    for (int i = 0; i < 8; i++) {
        CHECK(f[i] == (float)hard[i]);
        CHECK(d[i] == (double)hard[i]);
        CHECK(back[i] == (unsigned)floats[i]);
    }
    U4 few = {0xffffffff, 0x80000000, 3, 0};
    D4 e = to_double(few);
    U4 same = from_double(e + 0.75);
    for (int i = 0; i < 4; i++)
        CHECK(e[i] == (double)few[i] && same[i] == few[i]);
    F16 plus;
    for (int i = 0; i < 16; i++)
        plus[i] = (float)(i + 5);
    __m512 more = (__m512)plus;
    F16 sum = (F16)sums(_mm512_set1_ps(2), more, _mm512_set1_ps(3), _mm512_set1_ps(7), &more);
    for (int i = 0; i < 16; i++) {
        float n = (float)(i + 5), k = 2 * n + 3, l = 2 * k + 7, m = l * n + k, o = m * m + 2;
        CHECK(sum[i] == __builtin_fmaf(n, o, m) - 3);
    }
    static float table[64];
    static long long wide[64];
    I16 at;
    __m256i at_wide;
    for (int i = 0; i < 64; i++)
        table[i] = (float)i, wide[i] = i * 1000000007LL;
    for (int i = 0; i < 16; i++)
        at[i] = i * 7 % 40 - 20;
    F16 picked = (F16)pick(table + 20, (__m512i)at);
    at_wide = half((__m512i)at, 1);
    w.z = pick_wide(wide + 20, at_wide);
    for (int i = 0; i < 16; i++)
        CHECK(picked[i] == (float)(at[i] + 20));
    for (int i = 0; i < 8; i++)
        CHECK(w.l[i] == (at[i + 8] + 20) * 1000000007LL);
    printf("%d bad\n", bad);
    return bad != 0;
}
