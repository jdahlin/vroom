// x86-operators (arch/x64/vir/operators.cpp): a gather whose mask is all ones, a constant or two
// zeros compared for being equal, loads every lane, and the blend with its source is the gather.
// The mask is a value here: a variable of all ones counts, a call that returns another mask does
// not (the C walker looked at the expression and took it for all ones).
//
// Never: zeros compared for being unequal, equality with a number, a mask of the caller's.
// ROW: x86-operators
// TARGETS: x64
// STAGE: x86-operators
// FLAGS: -mavx2 -mfma
// COUNT: whole: = x86gather : 1
// COUNT: whole: x86gathermask : 0
// COUNT: whole: x86dot : 0
// COUNT: compared: = x86gather : 1
// COUNT: compared: x86gathermask : 0
// COUNT: compared: x86dot : 0
// COUNT: variable: = x86gather : 1
// COUNT: variable: x86dot : 0
// COUNT: quads: = x86gather : 1
// COUNT: quads: x86dot : 0
// COUNT: unequal: x86gathermask : 1
// COUNT: unequal: x86dot : 1
// COUNT: number: x86gathermask : 1
// COUNT: number: x86dot : 1
// COUNT: given: x86gathermask : 1
// COUNT: given: x86dot : 1
#include <immintrin.h>
__m256i whole(const int *p, __m256i at) { return _mm256_i32gather_epi32(p, at, 4); }
__m256 compared(const float *p, __m256i at) { return _mm256_i32gather_ps(p, at, 4); }
__m256i variable(const int *p, __m256i at, __m256i other)
{
    __m256i mask = _mm256_set1_epi32(-1);
    return _mm256_mask_i32gather_epi32(other, p, at, mask, 4);
}
__m256d quads(const double *p, __m128i at) { return _mm256_i32gather_pd(p, at, 8); }
__m256 unequal(const float *p, __m256i at, __m256 other)
{
    __m256 z = _mm256_setzero_ps();
    return _mm256_mask_i32gather_ps(other, p, at, _mm256_cmp_ps(z, z, _CMP_NEQ_OQ), 4);
}
__m256 number(const float *p, __m256i at, __m256 other)
{
    return _mm256_mask_i32gather_ps(other, p, at,
                                    _mm256_cmp_ps(other, _mm256_setzero_ps(), _CMP_EQ_OQ), 4);
}
__m256i given(const int *p, __m256i at, __m256i other, __m256i mask)
{
    return _mm256_mask_i32gather_epi32(other, p, at, mask, 4);
}
