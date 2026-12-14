/* vcc-requires: cpu-has=avx2 cpu-has=avx512f cpu-has=avx512bw cpu-has=avx512dq */
/* The halves of 256- and 512-bit integer vectors: vextracti128 and
 * vextracti64x4, the low and the high one; AVX2 and AVX-512 CPUs only */
#include "x86-cpu.h"
int printf(const char *, ...);
#ifdef __x86_64__
#include <immintrin.h>
__attribute__((noinline, target("avx2"))) static void half128(const long long *in, long long *out)
{
    __m256i v = _mm256_loadu_si256((const __m256i *)in);
    _mm_storeu_si128((__m128i *)out, _mm256_extracti128_si256(v, 1));
    _mm_storeu_si128((__m128i *)(out + 2), _mm256_extracti128_si256(v, 0));
}
__attribute__((noinline, target("avx512f,avx512bw"))) static void half256(const long long *in, long long *out)
{
    __m512i v = _mm512_loadu_si512(in);
    _mm256_storeu_si256((__m256i *)out, _mm512_extracti64x4_epi64(v, 1));
    _mm256_storeu_si256((__m256i *)(out + 4), _mm512_extracti64x4_epi64(v, 0));
}
__attribute__((noinline, target("avx2"))) static void permutes(const long long *in, long long *out)
{
    __m256i v = _mm256_loadu_si256((const __m256i *)in);
    __m256i w = _mm256_loadu_si256((const __m256i *)(in + 4));
    _mm256_storeu_si256((__m256i *)out, _mm256_permute4x64_epi64(v, 0x1b));
    _mm256_storeu_si256((__m256i *)(out + 4), _mm256_permute2x128_si256(v, w, 0x31));
    _mm256_storeu_si256((__m256i *)(out + 8), _mm256_permute2x128_si256(v, w, 0x20));
    _mm256_storeu_si256((__m256i *)(out + 12), _mm256_blend_epi32(v, w, 0x5a));
}
__attribute__((noinline, target("avx2"))) static void inserts(const long long *in, long long *out)
{
    __m256i v = _mm256_loadu_si256((const __m256i *)in);
    __m128i h = _mm_loadu_si128((const __m128i *)(in + 4));
    _mm256_storeu_si256((__m256i *)out, _mm256_inserti128_si256(v, h, 1));
    _mm256_storeu_si256((__m256i *)(out + 4), _mm256_inserti128_si256(v, h, 0));
}
__attribute__((noinline, target("avx512f,avx512bw,avx512dq"))) static void inserts512(const long long *in, long long *out)
{
    __m512i v = _mm512_loadu_si512(in);
    __m256i h = _mm256_loadu_si256((const __m256i *)(in + 2));
    _mm512_storeu_si512(out, _mm512_inserti64x4(v, h, 1));
    _mm256_storeu_si256((__m256i *)(out + 8), _mm512_extracti32x8_epi32(v, 1));
}
__attribute__((noinline, target("avx512f,avx512bw"))) static void permute512(const long long *in, long long *out, const int *idx)
{
    __m512i v = _mm512_loadu_si512(in);
    __m512i i = _mm512_loadu_si512(idx);
    _mm512_storeu_si512(out, _mm512_permutexvar_epi64(i, v));
    _mm512_storeu_pd(out + 8, _mm512_permutexvar_pd(i, _mm512_castsi512_pd(v)));
    _mm256_storeu_si256((__m256i *)(out + 16), _mm512_cvtepi32_epi16(v));
    _mm512_storeu_si512(out + 20, _mm512_permutexvar_epi32(i, v));
}
int main(void)
{
    long long in[8], out[28];
    int perm[16] = {7, 6, 5, 4, 3, 2, 1, 0, 3, 3, 1, 0, 15, 8, 9, 2};

    for (int i = 0; i < 8; i++)
        in[i] = 1000 + i * 17;
    if (cpu_supports("avx2")) {
        inserts(in, out);
        for (int i = 0; i < 8; i++)
            printf("%lld ", out[i]);
        printf("\n");
        permutes(in, out);
        for (int i = 0; i < 16; i++)
            printf("%lld ", out[i]);
        printf("\n");
        half128(in, out);
        printf("%lld %lld %lld %lld\n", out[0], out[1], out[2], out[3]);
    }
    if ((cpu_supports("avx512f") && cpu_supports("avx512bw"))) {
        inserts512(in, out);
        for (int i = 0; i < 12; i++)
            printf("%lld ", out[i]);
        printf("\n");
        permute512(in, out, perm);
        for (int i = 0; i < 28; i++)
            printf("%lld ", out[i]);
        printf("\n");
        half256(in, out);
        for (int i = 0; i < 8; i++)
            printf("%lld ", out[i]);
        printf("\n");
    }
    return 0;
}
#else
int main(void) { return 0; }
#endif
