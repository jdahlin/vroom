/* #pragma clang attribute push(__attribute__((target("..."))), apply_to = function): the functions up to the pop may
   use the features (Box2D's AVX2 solver); a function's own target and the outermost push come first, as in clang */
#if defined(__x86_64__)
#include <immintrin.h>

#pragma clang attribute push(__attribute__((target("avx2"))), apply_to = function)
static int sum(const int *p)
{
    __m256i v = _mm256_loadu_si256((const __m256i *)p);
    int out[8], total = 0;
    _mm256_storeu_si256((__m256i *)out, _mm256_add_epi32(v, v));
    for (int i = 0; i < 8; i++)
        total += out[i];
    return total;
}
#pragma clang attribute push(__attribute__((target("sse4.2"))), apply_to = function)
static int nested(const int *p)
{
    return _mm256_extract_epi32(_mm256_loadu_si256((const __m256i *)p), 7);
}
#pragma clang attribute pop
#pragma clang attribute pop
_Pragma("clang attribute named.push(__attribute__((target(\"bmi\"))), apply_to = function)")
static unsigned trailing(unsigned x) { return _tzcnt_u32(x); }
_Pragma("clang attribute named.pop")

int main(void)
{
    static const int values[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    if (__builtin_cpu_supports("avx2") && (sum(values) != 72 || nested(values) != 8))
        return 1;
    if (__builtin_cpu_supports("bmi") && trailing(8) != 3)
        return 2;
    return 0;
}
#else
int main(void) { return 0; }
#endif
