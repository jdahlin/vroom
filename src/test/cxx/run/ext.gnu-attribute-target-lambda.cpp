/* cxx-run-requires: cpu=x86_64, os!=windows, feature=avx2 */
/* [ext:gnu_attributes] target("features") of a lambda-expression: its
   operator() may use them (QtCore's qhash.cpp and qfloat16.cpp). */
#include <immintrin.h>

__attribute__((target("avx2"))) int plain(int n)
{
    auto add = [](__m256i &s, __m256i a) __attribute__((target("avx2"))) {
        s = _mm256_add_epi32(s, a);
    };
    __m256i s = _mm256_setzero_si256();
    add(s, _mm256_set1_epi32(n));
    add(s, _mm256_set1_epi32(2));
    return _mm256_extract_epi32(s, 3);
}

template <class T> __attribute__((target("avx2"))) int in_template(T n)
{
    __m256i s = _mm256_set1_epi32(n);
    auto twice = [&](auto by) __attribute__((target("avx2"))) {
        s = _mm256_mullo_epi32(s, _mm256_set1_epi32(by));
    };
    auto once = [&]() __attribute__((target("avx2"))) {
        s = _mm256_add_epi32(s, s);
    };
    twice(3);
    once();
    return _mm256_extract_epi32(s, 5);
}

int main()
{
    return plain(3) == 5 && in_template(7) == 42 ? 0 : 1;
}
