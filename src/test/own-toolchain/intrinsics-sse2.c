//% xfail kind=_mm_add_epi32 bug=T-own-toolchain
//% requires arch=x86_64
#include <emmintrin.h>

int main(void)
{
    __m128i sum = _mm_add_epi32(_mm_set1_epi32(40), _mm_set1_epi32(2));
    return _mm_cvtsi128_si32(sum) == 42 ? 0 : 1;
}
