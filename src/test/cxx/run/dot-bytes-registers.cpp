/* cxx-run-flags: -std=c++20 */
/* cxx-run-requires: cpu=x86_64, os!=windows */
/* The dot products of bytes (vpdpbusd) of 256 and 512 bits as instructions on registers, against
   the sums computed lane by lane: the accumulator also an operand, a loaded operand, a loop with
   several sums; and vectors of one scalar in every lane or in all but one. */
#include <immintrin.h>
extern "C" int printf(const char *, ...);
#define VNNI                                                                   \
    __attribute__((noinline,                                                   \
                   target("avx512f,avx512bw,avx512vl,avx512vnni")))
#define VEX __attribute__((noinline, target("avx2,avxvnni")))
typedef int Ints __attribute__((vector_size(16)));
typedef float Floats __attribute__((vector_size(16)));
typedef long long Longs __attribute__((vector_size(16)));

alignas(64) static unsigned char bytes[4][64];
static int failures;

/* the first `lanes` sums of sums + x * y, x unsigned and y signed */
static void reference(int *out, const void *sums, const void *x, const void *y,
                      int lanes)
{
    int from[16];
    __builtin_memcpy(from, sums, static_cast<unsigned long>(lanes) * 4);
    for (int i = 0; i < lanes; i++) {
        unsigned sum = static_cast<unsigned>(from[i]);
        for (int k = 0; k < 4; k++)
            sum += static_cast<unsigned>(
                static_cast<const unsigned char *>(x)[i * 4 + k] *
                static_cast<const signed char *>(y)[i * 4 + k]);
        out[i] = static_cast<int>(sum);
    }
}

static void check(const char *what, const void *got, const int *want, int lanes)
{
    if (__builtin_memcmp(got, want, static_cast<unsigned long>(lanes) * 4)) {
        printf("%s differs\n", what);
        failures++;
    }
}

VNNI void wide(__m512i *out, const __m512i *v)
{
    out[0] = _mm512_dpbusd_epi32(v[0], v[1], v[2]);
    __m512i sum = v[3];
    out[1] = _mm512_dpbusd_epi32(sum, sum, v[2]); /* the sums are x too */
    out[2] = _mm512_dpbusd_epi32(v[0], v[1], sum);
    out[3] = _mm512_add_epi32(sum, _mm512_dpbusd_epi32(v[1], v[2], sum));
}

VNNI void half(__m256i *out, const __m256i *v)
{
    out[0] = _mm256_dpbusd_epi32(v[0], v[1], v[2]);
    __m256i sum = v[3];
    out[1] = _mm256_dpbusd_epi32(sum, v[1], sum); /* the sums are y too */
    /* an operand at the end of the array: 32 bytes of it are read, not 64 */
    out[2] = _mm256_dpbusd_epi32(v[0], v[6], v[7]);
}

/* the same with AVX-VNNI's encoding */
VEX void half_vex(__m256i *out, const __m256i *v)
{
    out[0] = _mm256_dpbusd_avx_epi32(v[0], v[1], v[2]);
    __m256i sum = v[3];
    out[1] = _mm256_dpbusd_avx_epi32(sum, v[1], sum);
    out[2] = _mm256_dpbusd_avx_epi32(v[0], v[6], v[7]);
}

VNNI void loop(__m512i *out, const __m512i *v, const int *in, int count)
{
    __m512i sums[2] = {v[0], v[1]};
    for (int i = 0; i < count; i++)
        for (int k = 0; k < 2; k++)
            sums[k] =
                _mm512_dpbusd_epi32(sums[k], _mm512_set1_epi32(in[i]), v[2 + k]);
    out[0] = sums[0];
    out[1] = sums[1];
}

__attribute__((noinline)) Ints equal(int x)
{
    return Ints{x, x, x, x};
}
__attribute__((noinline)) Ints unequal(int x, int y)
{
    return Ints{x, y, x, x};
}
__attribute__((noinline)) Floats equal(float x)
{
    return Floats{x, x, x, x};
}
__attribute__((noinline)) Longs equal(long long x)
{
    return Longs{x, x};
}

static void half_check(const char *what,
                       void (*half)(__m256i *, const __m256i *))
{
    alignas(64) __m256i small[3];
    int want[24];
    half(small, reinterpret_cast<const __m256i *>(bytes));
    reference(want, bytes[0], bytes[0] + 32, bytes[1], 8);
    reference(want + 8, bytes[1] + 32, bytes[0] + 32, bytes[1] + 32, 8);
    reference(want + 16, bytes[0], bytes[3], bytes[3] + 32, 8);
    check(what, small, want, 24);
}

VNNI void dots()
{
    alignas(64) __m512i out[4];
    alignas(64) int want[4][16];
    const auto *v = reinterpret_cast<const __m512i *>(bytes);
    wide(out, v);
    reference(want[0], bytes[0], bytes[1], bytes[2], 16);
    reference(want[1], bytes[3], bytes[3], bytes[2], 16);
    reference(want[2], bytes[0], bytes[1], bytes[3], 16);
    reference(want[3], bytes[1], bytes[2], bytes[3], 16);
    int three[16];
    __builtin_memcpy(three, bytes[3], sizeof three);
    for (int i = 0; i < 16; i++)
        want[3][i] = static_cast<int>(static_cast<unsigned>(want[3][i]) +
                                      static_cast<unsigned>(three[i]));
    check("wide", out, want[0], 64);

    half_check("half", half);

    const int in[3] = {0x01ff807f, -2, 0x7f7f7f7f};
    loop(out, v, in, 3);
    for (int k = 0; k < 2; k++) {
        __builtin_memcpy(want[k], bytes[k], 64);
        for (int x : in) {
            int splat[16];
            for (int &lane : splat)
                lane = x;
            reference(want[k], want[k], splat, bytes[2 + k], 16);
        }
    }
    check("loop", out, want[0], 32);
}

int main()
{
    unsigned next = 1;
    for (auto &row : bytes)
        for (unsigned char &byte : row) {
            next = next * 1103515245 + 12345;
            byte = static_cast<unsigned char>(next >> 16);
        }
    if (__builtin_cpu_supports("avx512vnni") &&
        __builtin_cpu_supports("avx512bw") && __builtin_cpu_supports("avx512vl"))
        dots();
    if (__builtin_cpu_supports("avxvnni"))
        half_check("half_vex", half_vex);
    Ints a = equal(-7), b = unequal(3, 4);
    Floats c = equal(-0.0f);
    Longs d = equal(1LL << 40 | 5);
    printf("%d %d %d %d\n", a[0], a[1], a[2], a[3]);
    printf("%d %d %d %d\n", b[0], b[1], b[2], b[3]);
    printf("%g %g %g %g\n", c[0], c[1], c[2], c[3]);
    printf("%lld %lld\n", d[0], d[1]);
    printf("%d failures\n", failures);
}
