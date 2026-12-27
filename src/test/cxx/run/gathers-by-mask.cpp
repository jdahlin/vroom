/* cxx-run-requires: cpu=x86_64, os!=windows, feature=avx2 */
/* cxx-run-flags: -mavx2 -mfma */
/* A 256-bit gather loads the lanes its mask names; the others are the source's, and are not read
   (their indices are far outside of the array).  One whose mask is all ones loads every lane and
   evaluates its source all the same. */
#include <immintrin.h>
extern "C" int printf(const char *, ...);
#define N __attribute__((noinline))
static int calls;
static void show(__m256i v)
{
    int lane[8];
    _mm256_storeu_si256((__m256i *)lane, v);
    for (int i = 0; i < 8; i++)
        printf("%d ", lane[i]);
    printf("\n");
}
static void show(__m256 v)
{
    for (int i = 0; i < 8; i++)
        printf("%g ", (double)v[i]);
    printf("\n");
}
static void show(__m256d v)
{
    for (int i = 0; i < 4; i++)
        printf("%g ", v[i]);
    printf("\n");
}
N __m256i sevens()
{
    calls++;
    return _mm256_set1_epi32(7);
}
N __m256i words(const int *p, __m256i at) { return _mm256_i32gather_epi32(p, at, 4); }
/* the index is also the source, the result and read again */
N __m256i again(const int *p, __m256i at)
{
    __m256i x = _mm256_i32gather_epi32(p, at, 4);
    return _mm256_add_epi32(at, _mm256_i32gather_epi32(p, _mm256_and_si256(x, _mm256_set1_epi32(7)), 4));
}
N __m256i some(const int *p, __m256i at, __m256i other, __m256i mask)
{
    return _mm256_mask_i32gather_epi32(other, p, at, mask, 4);
}
/* the mask is read after the gather, which clears its copy */
N __m256i mask_again(const int *p, __m256i at, __m256i mask)
{
    return _mm256_xor_si256(_mm256_mask_i32gather_epi32(at, p, at, mask, 4), mask);
}
N __m256i evaluated(const int *p, __m256i at)
{
    return _mm256_mask_i32gather_epi32(sevens(), p, at, _mm256_set1_epi32(-1), 4);
}
N __m256i assigned(const int *p, __m256i at, __m256i mask, bool other)
{
    __m256i m = _mm256_set1_epi32(-1);
    if (other)
        m = mask;
    return _mm256_mask_i32gather_epi32(at, p, at, m, 4);
}
N __m256 floats(const float *p, __m256i at) { return _mm256_i32gather_ps(p, at, 4); }
N __m256 some_floats(const float *p, __m256i at, __m256 other, __m256 x)
{
    return _mm256_mask_i32gather_ps(other, p, at, _mm256_cmp_ps(x, _mm256_setzero_ps(), _CMP_EQ_OQ), 4);
}
N __m256 no_floats(const float *p, __m256i at, __m256 other)
{
    __m256 z = _mm256_setzero_ps();
    return _mm256_mask_i32gather_ps(other, p, at, _mm256_cmp_ps(z, z, _CMP_NEQ_OQ), 4);
}
N __m256d quads(const double *p, __m128i at) { return _mm256_i32gather_pd(p, at, 8); }
N __m256d some_quads(const double *p, __m128i at, __m256d other, __m256d mask)
{
    return _mm256_mask_i32gather_pd(other, p, at, mask, 8);
}
/* (the scale is not the size of a lane) */
N __m256i longs(const long long *p, __m128i at) { return _mm256_i32gather_epi64(p, at, 4); }
int main()
{
    int p[8] = {10, 11, 12, 13, 14, 15, 16, 17};
    float f[8] = {.5f, 1.5f, 2.5f, 3.5f, 4.5f, 5.5f, 6.5f, 7.5f};
    double d[4] = {.25, 1.25, 2.25, 3.25};
    const int far = 0x10000000;
    __m256i at = _mm256_setr_epi32(7, 6, 5, 4, 3, 2, 1, 0);
    __m256i wild = _mm256_setr_epi32(7, far, 5, far, far, 2, far, 0);
    /* (only the sign bit of a lane counts) */
    __m256i mask = _mm256_setr_epi32(-1, 0x7fffffff, (int)0x80000000, 0, 1, -5, 0, -1);
    __m256i other = _mm256_setr_epi32(-1, -2, -3, -4, -5, -6, -7, -8);
    __m256 zeros = _mm256_setr_ps(0, 1, 0, 2, 3, -0.f, 4, 0);
    show(words(p, at));
    show(again(p, at));
    show(some(p, wild, other, mask));
    show(mask_again(p, wild, mask));
    show(evaluated(p, at));
    show(assigned(p, at, mask, false));
    show(assigned(p, wild, mask, true));
    show(floats(f, at));
    show(some_floats(f, wild, _mm256_set1_ps(9), zeros));
    show(no_floats(f, _mm256_set1_epi32(far), _mm256_set1_ps(9)));
    __m128i low = _mm_setr_epi32(3, 1, 0, 2);
    show(quads(d, low));
    show(some_quads(d, _mm_setr_epi32(far, 1, 0, far), _mm256_set1_pd(8), _mm256_setr_pd(1, -1, -0., 2)));
    show(longs((const long long *)p, _mm_setr_epi32(0, 1, 2, 5)));
    printf("%d\n", calls);
}
