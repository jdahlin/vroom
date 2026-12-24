// x86-operators: `and` with a mask of what a shift down leaves in each lane is the shift's result
// (Skia's 8-bit scale: _mm_srli_epi16(x, 8) & 0xff in each word); one with a bit less stays.
// ROW: x86-operators
// TARGETS: x64
// STAGE: x86-operators
// COUNT: words: = and : 0
// COUNT: wider: = and : 0
// COUNT: dwords: = and : 0
// COUNT: narrower: = and : 1
// COUNT: left: = and : 1
// COUNT: signs: = and : 1
#include <emmintrin.h>

__m128i words(__m128i x)
{
    return _mm_and_si128(_mm_srli_epi16(x, 8), _mm_set1_epi16(0xff));
}

/* more than the shift leaves */
__m128i wider(__m128i x)
{
    return _mm_and_si128(_mm_set1_epi16(0x1ff), _mm_srli_epi16(x, 8));
}

__m128i dwords(__m128i x)
{
    return _mm_and_si128(_mm_srli_epi32(x, 24), _mm_set1_epi32(0xff));
}

/* never: bit 7 of each word goes */
__m128i narrower(__m128i x)
{
    return _mm_and_si128(_mm_srli_epi16(x, 8), _mm_set1_epi16(0x7f));
}

/* never: the bits are above */
__m128i left(__m128i x)
{
    return _mm_and_si128(_mm_slli_epi16(x, 8), _mm_set1_epi16(0xff));
}

/* never: copies of the sign come down */
__m128i signs(__m128i x)
{
    return _mm_and_si128(_mm_srai_epi16(x, 8), _mm_set1_epi16(0xff));
}
