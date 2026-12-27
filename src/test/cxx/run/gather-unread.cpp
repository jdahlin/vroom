/* cxx-run-requires: cpu=x86_64, os!=windows, feature=avx2 */
/* cxx-run-flags: -mavx2 */
/* A 256-bit gather that nobody reads, with every vector register but the scratch ones live: its
   destination was the register of its mask, which is no instruction. */
#include <immintrin.h>
extern "C" int printf(const char *, ...);
__attribute__((noinline)) int sum(const int *p, __m256i at)
{
    __m256i v[15];
    __m256i a = _mm256_loadu_si256((const __m256i *)p), b = _mm256_slli_epi32(a, 1), c = _mm256_slli_epi32(a, 2),
            d = _mm256_slli_epi32(a, 3), e = _mm256_slli_epi32(a, 4), f = _mm256_slli_epi32(a, 5),
            g = _mm256_slli_epi32(a, 6), h = _mm256_slli_epi32(a, 7), i = _mm256_slli_epi32(a, 8),
            j = _mm256_slli_epi32(a, 9), k = _mm256_slli_epi32(a, 10), l = _mm256_slli_epi32(a, 11),
            m = _mm256_slli_epi32(a, 12), n = _mm256_slli_epi32(a, 13);
    (void)_mm256_i32gather_epi32(p, at, 4);
    __m256i s = _mm256_xor_si256(a, b);
    s = _mm256_xor_si256(_mm256_add_epi32(s, c), d);
    s = _mm256_xor_si256(_mm256_add_epi32(s, e), f);
    s = _mm256_xor_si256(_mm256_add_epi32(s, g), h);
    s = _mm256_xor_si256(_mm256_add_epi32(s, i), j);
    s = _mm256_xor_si256(_mm256_add_epi32(s, k), l);
    s = _mm256_xor_si256(_mm256_add_epi32(s, m), n);
    s = _mm256_add_epi32(s, at);
    _mm256_storeu_si256(v, s);
    int r = 0;
    for (int q = 0; q < 8; q++)
        r += ((int *)v)[q] * (q + 1);
    return r;
}
int main()
{
    int p[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    printf("%d\n", sum(p, _mm256_setr_epi32(7, 6, 5, 4, 3, 2, 1, 0)));
}
