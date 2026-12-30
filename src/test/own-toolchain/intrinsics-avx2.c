//% xfail kind=immintrin.h bug=T-own-toolchain
//% requires arch=x86_64
//% flags -mavx2
#include <immintrin.h>

int main(void)
{
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx2"))
        return 0;
    __m256i sum = _mm256_add_epi32(_mm256_set1_epi32(40), _mm256_set1_epi32(2));
    return _mm256_extract_epi32(sum, 7) == 42 ? 0 : 1;
}
