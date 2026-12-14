/* vcc-requires: cpu-has=avx2 cpu-has=avx512f cpu-has=avx512bw */
/* The gathers of every lane (AVX2 ymm, AVX-512 zmm), dwords, floats and
 * qwords, the scale 1, 4 and 8; AVX2 and AVX-512 CPUs only */
#include "x86-cpu.h"
int printf(const char *, ...);
#ifdef __x86_64__
#include <immintrin.h>
__attribute__((noinline, target("avx2"))) static void narrow(const int *base, const int *idx, int *out, const long long *qbase, long long *qout)
{
    __m256i i = _mm256_loadu_si256((const __m256i *)idx);
    _mm256_storeu_si256((__m256i *)out, _mm256_i32gather_epi32(base, i, 4));
    __m128i h = _mm_loadu_si128((const __m128i *)idx);
    _mm256_storeu_si256((__m256i *)qout, _mm256_i32gather_epi64(qbase, h, 8));
}
__attribute__((noinline, target("avx2"))) static void floats(const float *base, const int *idx, float *out)
{
    _mm256_storeu_ps(out, _mm256_i32gather_ps(base, _mm256_loadu_si256((const __m256i *)idx), 4));
}
__attribute__((noinline, target("avx512f,avx512bw"))) static void wide(const int *base, const int *idx, int *out, const float *fbase, float *fout, const long long *qbase, long long *qout)
{
    __m512i i = _mm512_loadu_si512(idx);
    _mm512_storeu_si512(out, _mm512_i32gather_epi32(i, base, 4));
    _mm512_storeu_ps(fout, _mm512_i32gather_ps(i, fbase, 4));
    __m256i h = _mm256_loadu_si256((const __m256i *)idx);
    _mm512_storeu_si512(qout, _mm512_i32gather_epi64(h, qbase, 8));
}
int main(void)
{
    int data[64], idx[16], out[16];
    float fdata[64], fout[16];
    long long qdata[64], qout[16];

    for (int i = 0; i < 64; i++) {
        data[i] = i * 31 + 7;
        fdata[i] = (float)i * 0.5f;
        qdata[i] = i * 100000007ll;
    }
    for (int i = 0; i < 16; i++)
        idx[i] = (i * 13) % 61;
    if (cpu_supports("avx2")) {
        narrow(data, idx, out, qdata, qout);
        for (int i = 0; i < 8; i++)
            printf("%d ", out[i]);
        for (int i = 0; i < 4; i++)
            printf("%lld ", qout[i]);
        floats(fdata, idx, fout);
        for (int i = 0; i < 8; i++)
            printf("%g ", fout[i]);
        printf("\n");
    }
    if (cpu_supports("avx512f") && cpu_supports("avx512bw")) {
        wide(data, idx, out, fdata, fout, qdata, qout);
        for (int i = 0; i < 16; i++)
            printf("%d %g ", out[i], fout[i]);
        for (int i = 0; i < 8; i++)
            printf("%lld ", qout[i]);
        printf("\n");
    }
    return 0;
}
#else
int main(void) { return 0; }
#endif
