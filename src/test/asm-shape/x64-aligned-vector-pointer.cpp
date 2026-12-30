/* A 16-byte load through a pointer to __m128i is its reader's memory operand, also in a translation
 * unit that names __m128i_u, the same type with alignment 1 (Lowering::pointee_alignment).
 *
 * Why: emmintrin.h names it, so every access through a pointer was one of alignment 1 and no SSE
 * instruction took its operand from memory: 5% of the instructions Stockfish runs.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * MATCH: parameter: paddw\s+0?\(%rsi\), %xmm
 * MATCH: cast: paddw\s+0?\(%rsi\), %xmm
 * MATCH: local: paddw\s+16\(%rsi\), %xmm
 * MATCH: _Z8instanceIsEDv2_xS0_PKT_: paddw\s+16\(%rdi\), %xmm
 * NO-MATCH: unaligned_parameter: paddw\s+[0-9]*\(
 *
 * (a cast to __m128i_u *, or a typedef-name of that, makes the whole file careful:
 * test/cxx/run/unaligned-vector-pointers.cpp)
 */
#include <emmintrin.h>

extern "C" {
__m128i parameter(const __m128i *a, const __m128i *b)
{
    return _mm_add_epi16(*a, *b);
}
__m128i cast(const short *a, const short *b)
{
    return _mm_add_epi16(*reinterpret_cast<const __m128i *>(a),
                         *reinterpret_cast<const __m128i *>(b));
}
__m128i local(const short *a, const short *b)
{
    const __m128i *x = reinterpret_cast<const __m128i *>(a);
    auto *y = reinterpret_cast<const __m128i *>(b);
    return _mm_add_epi16(x[1], y[1]);
}
/* never: it may be anywhere */
__m128i unaligned_parameter(const __m128i_u *a, const __m128i_u *b)
{
    return _mm_add_epi16(*a, *b);
}
}

template <class T> __m128i instance(__m128i x, const T *b)
{
    auto *y = reinterpret_cast<const __m128i *>(b);
    return _mm_add_epi16(x, y[1]);
}
template __m128i instance(__m128i, const short *);
