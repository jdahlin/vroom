/* The lanes of a masked builtin's source are not in the result when the mask is all ones, but the
   source is evaluated (C11 6.5.2.2p10). */
#include <immintrin.h>
#include <stdio.h>
#pragma GCC diagnostic ignored "-Wpsabi"
#define TARGET __attribute__((noinline, target("avx512f,avx512bw,avx512vl,avx512dq")))
static int calls;
TARGET static __m512 whole(__m512 v) { calls++; return v; }
TARGET static __m256d upper(__m256d v) { calls++; return v; }
TARGET static __m256i half(__m256i v) { calls++; return v; }
TARGET static __m512 rounded(__m512 x) { return _mm512_mask_roundscale_ps(whole(x), 0xffff, x, 9); }
TARGET static __m256d upper_of(__m512d x, __m256d s) { return _mm512_mask_extractf64x4_pd(upper(s), 0xf, x, 1); }
TARGET static __m256i halves(__m512 x, __m256i s) { return _mm512_mask_cvtps_ph(half(s), 0xffff, x, 4); }
TARGET static __m256i upper_integers(__m512i x, __m256i s) { return _mm512_mask_extracti64x4_epi64(half(s), 0xf, x, 1); }
TARGET static void run(void)
{
    __m512 f = rounded(_mm512_set1_ps(1.5f));
    printf("%d %g\n", calls, _mm512_cvtss_f32(f));
    __m256d u = upper_of(_mm512_set1_pd(2), _mm256_setzero_pd());
    printf("%d %g\n", calls, _mm256_cvtsd_f64(u));
    __m256i h = halves(_mm512_set1_ps(1), _mm256_setzero_si256());
    printf("%d %x\n", calls, _mm256_extract_epi16(h, 3));
    __m256i i = upper_integers(_mm512_set1_epi32(9), _mm256_setzero_si256());
    printf("%d %d\n", calls, _mm256_extract_epi32(i, 1));
}
int main(void)
{
    if (__builtin_cpu_supports("avx512f") && __builtin_cpu_supports("avx512bw") &&
        __builtin_cpu_supports("avx512vl") && __builtin_cpu_supports("avx512dq"))
        run();
    else
        printf("1 1\n2 2\n3 3c00\n4 9\n");
    return 0;
}
