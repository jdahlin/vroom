/* A vector of constants is loaded whole from read-only data (vir/pass/vector-constants.cpp).
 *
 * Why: it was stored to the frame piece by piece and read back, a load no store can be
 * forwarded to: Skia's swizzles waited for it in each round, 30 times clang's cycles.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -std=c++20 -mavx2
 * MATCH: _Z7literalv: \.LCPV\d+_0\(%rip\), %xmm0
 * NO-MATCH: _Z7literalv: movss|pinsr|movd
 * MATCH: _Z5tableDv4_x: \.LCPV\d+_0\(%rip\), %ymm
 * MATCH: _Z5tableDv4_x: vpshufb
 * NO-MATCH: _Z5tableDv4_x: movb|\(%rsp\)|\(%rbp\)
 * MATCH: _Z4zerov: pxor
 * NO-MATCH: _Z4zerov: \.LC
 * Never: a lane that is not constant.
 * NO-MATCH: _Z8variablei: \.LCPV
 */
#include <immintrin.h>
typedef int Four __attribute__((vector_size(16)));
Four literal()
{
    return Four{1, 1, -1, -1};
}
Four zero()
{
    return Four{0, 0, 0, 0};
}
Four variable(int x)
{
    return Four{x, 1, 2, 3};
}
__m256i table(__m256i v)
{
    return _mm256_shuffle_epi8(
        v, _mm256_setr_epi8(2, 1, 0, 3, 6, 5, 4, 7, 10, 9, 8, 11, 14, 13, 12,
                            15, 2, 1, 0, 3, 6, 5, 4, 7, 10, 9, 8, 11, 14, 13,
                            12, 15));
}
