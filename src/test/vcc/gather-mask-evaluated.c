/* vcc-requires: cpu-has=avx2 cpu-has=avx512f cpu-has=avx512bw */
/* A gather of every lane reads neither its source nor its mask; what evaluating them does is done. */
#include "x86-cpu.h"
int printf(const char *, ...);
#ifdef __x86_64__
#include <immintrin.h>
static int calls[9], table[64];
__attribute__((target("avx2"))) static int narrow(void)
{
    __m256i at = _mm256_setzero_si256();
    __m256i a = _mm256_mask_i32gather_epi32((calls[0]++, at), table, at, _mm256_set1_epi32(-1), 4);
    __m256i b = _mm256_mask_i32gather_epi32(at, table, at, _mm256_set1_epi32((calls[1]++, -1)), 4);
    __m256i c = _mm256_mask_i32gather_epi32(at, table, at, (calls[2]++, _mm256_set1_epi32(-1)), 4);
    __m256i d = _mm256_i32gather_epi32((calls[3]++, table), (calls[4]++, at), 4);
    return _mm256_extract_epi32(_mm256_add_epi32(_mm256_add_epi32(a, b), _mm256_add_epi32(c, d)), 5);
}
__attribute__((target("avx512f,avx512bw"))) static int wide(void)
{
    __m512i at = _mm512_setzero_si512(), src = _mm512_set1_epi32(9);
    __m512i a = _mm512_mask_i32gather_epi32(src, (calls[5]++, 0xffff), at, table, 4);
    __m512i b = _mm512_mask_i32gather_epi32((calls[6]++, src), 0xffff, at, table, 4);
    __m512i c = _mm512_mask_i32gather_epi32(src, 0xffff, (calls[7]++, at), (calls[8]++, table), 4);
    return _mm512_reduce_add_epi32(_mm512_add_epi32(a, _mm512_add_epi32(b, c)));
}
#endif
int main(void)
{
#ifdef __x86_64__
    table[0] = 1;
    int n = narrow(), w = wide();
    for (int i = 0; i < 9; i++)
        printf("%d ", calls[i]);
    printf("%d %d\n", n, w);
#endif
    return 0;
}
