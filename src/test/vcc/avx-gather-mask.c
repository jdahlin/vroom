/* A 256-bit gather is of every lane only when its mask is known to be all ones: not for any call
   with an argument of -1, nor for a variable that was all ones before.  Its first operand is
   evaluated also when no lane of it is in the result. */
#include <immintrin.h>
#include <stdio.h>
#pragma GCC diagnostic ignored "-Wpsabi"
#define TARGET __attribute__((noinline, target("avx2")))
static int calls;
TARGET static __m256i lanes_below(int n)
{
    return _mm256_cmpgt_epi32(_mm256_set1_epi32(n + 4), _mm256_setr_epi32(0, 1, 2, 3, 4, 5, 6, 7));
}
TARGET static __m256i seven(void)
{
    calls++;
    return _mm256_set1_epi32(7);
}
TARGET static __m256i by_call(const int *p, __m256i at)
{
    return (__m256i)__builtin_ia32_gatherd_d256((__v8si)_mm256_set1_epi32(7), p, (__v8si)at, (__v8si)lanes_below(-1), 4);
}
TARGET static __m256i by_variable(const int *p, __m256i at)
{
    __v8si mask = {-1, -1, -1, -1, -1, -1, -1, -1};
    if (p)
        mask = (__v8si)lanes_below(-2);
    return (__m256i)__builtin_ia32_gatherd_d256((__v8si)_mm256_set1_epi32(7), p, (__v8si)at, mask, 4);
}
TARGET static __m256i source(const int *p, __m256i at)
{
    return (__m256i)__builtin_ia32_gatherd_d256((__v8si)seven(), p, (__v8si)at, (__v8si)_mm256_set1_epi32(-1), 4);
}
TARGET static void run(void)
{
    int p[8] = {10, 11, 12, 13, 14, 15, 16, 17}, r[24];
    __m256i at = _mm256_setr_epi32(7, 6, 5, 4, 3, 2, 1, 0);
    _mm256_storeu_si256((__m256i *)r, by_call(p, at));
    _mm256_storeu_si256((__m256i *)(r + 8), by_variable(p, at));
    _mm256_storeu_si256((__m256i *)(r + 16), source(p, at));
    for (int i = 0; i < 24; i++)
        printf("%d ", r[i]);
    printf("\n%d\n", calls);
}
int main(void)
{
    if (__builtin_cpu_supports("avx2"))
        run();
    return 0;
}
