/* cxx-run-requires: cpu=x86_64, os!=windows, feature=avx512bw */
/* cxx-run-flags: -march=x86-64-v4 */
/* A blend by a mask that came from a compare of lanes is a choice by the lanes themselves only when
   the mask still has a bit for each: not when it was cut to 8 bits on the way, nor when two
   constants that share no bit were and'ed to the lanes.  A builtin whose mask is all ones still
   evaluates the operand whose lanes the mask replaces. */
#include <immintrin.h>
extern "C" int printf(const char *, ...);
#define N __attribute__((noinline))
typedef int I16 __attribute__((vector_size(64)));
static void show(__m512i v)
{
    int lane[16];
    _mm512_storeu_si512(lane, v);
    for (int i = 0; i < 16; i++)
        printf("%d ", lane[i]);
    printf("\n");
}
static inline __m512i less(__m512i a, __m512i b) { return (__m512i)((I16)a < (I16)b); }
N __m512i whole(__m512i a, __m512i b, __m512i x, __m512i y) { __m512i c = less(a, b); return _mm512_mask_blend_epi32(_mm512_test_epi32_mask(c, c), x, y); }
N __m512i cut(__m512i a, __m512i b, __m512i x, __m512i y) { __m512i c = less(a, b); return _mm512_mask_blend_epi32((__mmask8)_mm512_test_epi32_mask(c, c), x, y); }
N __m512i cut_signed(__m512i a, __m512i b, __m512i x, __m512i y) { __m512i c = less(a, b); return _mm512_mask_blend_epi32((__mmask16)(signed char)_mm512_test_epi32_mask(c, c), x, y); }
N __m512i apart(__m512i a, __m512i b, __m512i x, __m512i y) { return _mm512_mask_blend_epi32(_mm512_test_epi32_mask(_mm512_and_si512(less(a, b), _mm512_set1_epi32(1)), _mm512_set1_epi32(2)), x, y); }
N __m512i sharing(__m512i a, __m512i b, __m512i x, __m512i y) { return _mm512_mask_blend_epi32(_mm512_test_epi32_mask(_mm512_and_si512(less(a, b), _mm512_set1_epi32(3)), _mm512_set1_epi32(2)), x, y); }
static int calls;
N __m512i source(__m512i v) { calls++; return v; }
N __m512i gather(const int *p, __m512i at) { return _mm512_mask_i32gather_epi32(source(at), 0xffff, at, p, 4); }
N __m512 whole_source(__m512 v) { calls++; return v; }
N __m256d upper_source(__m256d v) { calls++; return v; }
N __m256i half_source(__m256i v) { calls++; return v; }
N __m512 rounded(__m512 x) { return _mm512_mask_roundscale_ps(whole_source(x), 0xffff, x, 9); }
N __m256d upper(__m512d x, __m256d s) { return _mm512_mask_extractf64x4_pd(upper_source(s), 0xf, x, 1); }
N __m256i halves(__m512 x, __m256i s) { return _mm512_mask_cvtps_ph(half_source(s), 0xffff, x, 4); }
N __m256i upper_integers(__m512i x, __m256i s) { return _mm512_mask_extracti64x4_epi64(half_source(s), 0xf, x, 1); }
int main()
{
    int table[32];
    for (int i = 0; i < 32; i++)
        table[i] = i * i;
    const __m512i at = _mm512_set_epi32(15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0);
    const __m512i odd = _mm512_and_si512(at, _mm512_set1_epi32(1)), one = _mm512_set1_epi32(1);
    const __m512i x = _mm512_set1_epi32(5), y = _mm512_set1_epi32(9);
    show(whole(odd, one, x, y));
    show(cut(odd, one, x, y));
    show(cut_signed(odd, one, x, y));
    show(cut_signed(one, odd, x, y));
    show(apart(odd, one, x, y));
    show(sharing(odd, one, x, y));
    show(gather(table, at));
    printf("%d\n", calls);
    const __m512 f = rounded(_mm512_set1_ps(1.5f));
    printf("%d %g\n", calls, _mm512_cvtss_f32(f));
    const __m256d u = upper(_mm512_set1_pd(2), _mm256_setzero_pd());
    printf("%d %g\n", calls, _mm256_cvtsd_f64(u));
    const __m256i h = halves(_mm512_set1_ps(1), _mm256_setzero_si256());
    printf("%d %x\n", calls, _mm256_extract_epi16(h, 3));
    const __m256i i = upper_integers(at, _mm256_setzero_si256());
    printf("%d %d\n", calls, _mm256_extract_epi32(i, 1));
}
