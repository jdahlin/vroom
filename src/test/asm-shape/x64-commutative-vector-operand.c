/* The second operand dies and the first lives on: a commutative operation is made in the second
 * one's register, with no copy (the allocator's VirEditSwap); a subtraction cannot.
 *
 * Why: Skia's scale of bytes, x * y + x in 16-bit lanes, copied x before every pmullw (the A8
 * mask blend, 72 instructions a round for clang's 46), and scalar code did the same.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * TEXT: scale: pmullw\t%xmm0, %xmm1\n\tpaddw\t%xmm1, %xmm0
 * TEXT: masks: andl\t%edi, %esi
 * NO-TEXT: masks: movl\t%edi, %e
 * TEXT: difference: movaps
 */
#include <emmintrin.h>

__m128i scale(__m128i x, __m128i y)
{
    return _mm_add_epi16(_mm_mullo_epi16(x, y), x);
}

int masks(int x, int y)
{
    return (x & y) * x;
}

/* never: x - y made in y's register would be y - x */
__m128i difference(__m128i x, __m128i y)
{
    return _mm_mullo_epi16(_mm_sub_epi16(x, y), x);
}
