/* #pragma clang attribute push(__attribute__((target("..."))), apply_to = function): the functions
   declared until the pop have the features (streamvbyte and CRoaring compile their vector code
   so).  A function's own target attribute wins, and of nested regions the outermost, as in clang. */
#if defined(__x86_64__)
#include <immintrin.h>

#define TEXT_(a) #a
#define TEXT(a) TEXT_(a)
#define REGION(T) _Pragma(TEXT(clang attribute push(__attribute__((target(T))), apply_to = function)))
#define END _Pragma("clang attribute pop")

REGION("ssse3," "sse4.1")
static __attribute__((noinline)) int shifted(const char *p)
{
    __m128i v = _mm_loadu_si128((const __m128i *)p);
    return _mm_extract_epi8(_mm_alignr_epi8(v, v, 3), 0);
}
static int declared_inside(const char *p);
#pragma clang attribute inner.push(__attribute__((noinline)), apply_to = function)
static int nested(const char *p)
{
    return _mm_extract_epi8(_mm_loadu_si128((const __m128i *)p), 5);
}
#pragma clang attribute inner.pop
static __attribute__((noinline, target("avx2"))) int own(const char *p)
{
    __m256i v = _mm256_loadu_si256((const __m256i *)p);
    return _mm256_extract_epi8(_mm256_add_epi8(v, v), 31);
}
END

static __attribute__((noinline)) int declared_inside(const char *p)
{
    return _mm_extract_epi8(_mm_loadu_si128((const __m128i *)p), 7);
}

int main(void)
{
    char bytes[32];
    for (int i = 0; i < 32; i++)
        bytes[i] = (char)i;
    if (__builtin_cpu_supports("sse4.1") &&
        (shifted(bytes) != 3 || nested(bytes) != 5 || declared_inside(bytes) != 7))
        return 1;
    if (__builtin_cpu_supports("avx2") && own(bytes) != 62)
        return 2;
    return 0;
}
#else
int main(void)
{
    return 0;
}
#endif
