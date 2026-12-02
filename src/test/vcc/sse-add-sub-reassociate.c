/* x + (y - z) on integer vector lanes computed as (x + y) - z (the same value, wrapping),
 * each load then a memory operand: every lane width, the difference on either side, used
 * twice (kept), and an accumulator tile of 16 registers.  SSE2: every x86-64 CPU. */
int printf(const char *, ...);
#ifdef __x86_64__
#include <immintrin.h>

__attribute__((noinline)) static void tile(__m128i *t, const __m128i *w, const int *add,
                                           const int *rem, int n)
{
    __m128i acc[16];
    for (int k = 0; k < 16; k++)
        acc[k] = t[k];
    for (int i = 0; i < n; i++) {
        const __m128i *a = w + add[i] * 16, *r = w + rem[i] * 16;
        for (int k = 0; k < 16; k++)
            acc[k] = _mm_add_epi16(acc[k], _mm_sub_epi16(a[k], r[k]));
    }
    for (int k = 0; k < 16; k++)
        t[k] = acc[k];
}

__attribute__((noinline)) static __m128i widths(const __m128i *a, int n)
{
    __m128i x = _mm_set1_epi32(7);
    for (int i = 0; i + 2 < n; i++) {
        x = _mm_add_epi8(x, _mm_sub_epi8(a[i], a[i + 1]));
        x = _mm_add_epi16(_mm_sub_epi16(a[i + 2], a[i]), x); /* difference first */
        x = _mm_add_epi32(x, _mm_sub_epi32(a[i + 1], a[i + 2]));
        x = _mm_add_epi64(x, _mm_sub_epi64(a[i], x));       /* z is x itself */
        __m128i d = _mm_sub_epi16(a[i], a[i + 2]);          /* used twice */
        x = _mm_xor_si128(_mm_add_epi16(x, d), d);
    }
    return x;
}

int main(void)
{
    __m128i w[8 * 16], t[16], v[12];
    int add[5] = {1, 3, 5, 7, 2}, rem[5] = {0, 2, 4, 6, 1};
    unsigned long h = 0;

    for (int i = 0; i < 8 * 16; i++)
        w[i] = _mm_set_epi16((short)(i * 3), (short)-i, (short)(i * i), 5, (short)(30000 + i),
                             (short)(i << 7), 1, (short)(i ^ 0x5555));
    for (int k = 0; k < 16; k++)
        t[k] = _mm_set1_epi16((short)(k * 1000 - 7000));
    for (int i = 0; i < 12; i++)
        v[i] = _mm_set_epi32(i * 0x01020304, -i, 0x7fffffff - i, i * i * 1234567);
    tile(t, w, add, rem, 5);
    __m128i r = widths(v, 12);
    for (int k = 0; k < 16; k++)
        for (int j = 0; j < 2; j++)
            h = h * 31 + (unsigned long)((long long *)&t[k])[j];
    printf("%lx %llx %llx\n", h, (unsigned long long)_mm_cvtsi128_si64(r),
           (unsigned long long)_mm_cvtsi128_si64(_mm_unpackhi_epi64(r, r)));
    return 0;
}
#else
int main(void)
{
    printf("not x86-64\n");
    return 0;
}
#endif
