//% requires arch=x86_64
//% flags -mavx2 -mfma -mf16c -mbmi2
/* The parts of <immintrin.h> under their own names, each first in its file as Skia's skcms has them. */
#include <fmaintrin.h>
#include <f16cintrin.h>
#include <bmi2intrin.h>
#include <avx2intrin.h>
#include <avx512dqintrin.h>
#include <avxintrin.h>
#include <smmintrin.h>

int main(void)
{
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx2") || !__builtin_cpu_supports("fma") ||
        !__builtin_cpu_supports("f16c") || !__builtin_cpu_supports("bmi2"))
        return 0;
    __m256 two = _mm256_set1_ps(2);
    __m256 seven = _mm256_fmadd_ps(two, two, _mm256_set1_ps(3));
    __m256 back = _mm256_cvtph_ps(_mm256_cvtps_ph(seven, 0));
    if (_mm256_movemask_ps(_mm256_cmp_ps(back, _mm256_set1_ps(7), _CMP_EQ_OQ)) != 0xff)
        return 1;
    if (_pext_u32(0xf0, 0x30) != 3)
        return 2;
    return sizeof(__m512i) == 64 && sizeof(__mmask16) == 2 ? 0 : 3;
}
