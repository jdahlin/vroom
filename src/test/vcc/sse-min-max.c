/* _mm_min_ps/_mm_max_ps (built as a vector compare and bit select): the
 * second operand when either is a NaN or both are zeros, as the instruction */
int printf(const char *, ...);
#ifdef __x86_64__
#include <xmmintrin.h>
#include <string.h>
static void show(const char *what, __m128 v)
{
    float f[4];
    unsigned u[4];
    _mm_storeu_ps(f, v);
    memcpy(u, f, sizeof u);
    printf("%s %08x %08x %08x %08x\n", what, u[0], u[1], u[2], u[3]);
}
__attribute__((noinline)) static __m128 mn(__m128 a, __m128 b) { return _mm_min_ps(a, b); }
__attribute__((noinline)) static __m128 mx(__m128 a, __m128 b) { return _mm_max_ps(a, b); }
__attribute__((noinline)) static __m128 clamp(__m128 x)
{
    return _mm_max_ps(_mm_min_ps(x, _mm_set1_ps(1.0f)), _mm_setzero_ps());
}
int main(void)
{
    float nan = __builtin_nanf("");
    __m128 a = _mm_setr_ps(1.0f, -0.0f, nan, 3.0f);
    __m128 b = _mm_setr_ps(2.0f, 0.0f, 5.0f, nan);
    show("min", mn(a, b));
    show("min", mn(b, a));
    show("max", mx(a, b));
    show("max", mx(b, a));
    show("clamp", clamp(_mm_setr_ps(-2.0f, 0.5f, 7.0f, nan)));
    return 0;
}
#else
int main(void) { return 0; }
#endif
