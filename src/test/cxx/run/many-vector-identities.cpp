/* cxx-run-requires: cpu=x86_64, os!=windows, feature=avx512bw */
/* cxx-run-flags: -march=x86-64-v4 */
/* More vector operations that are their operand (a shift by 0, lanes
   that are all ones or zero compared with zero)
   in one function than the x86-operators row remembers: the rest stay as they are. */
#include <immintrin.h>
extern "C" int printf(const char *, ...);
#define SHIFT(i) _mm_storeu_si128(to + (i), _mm_slli_epi32(_mm_loadu_si128(from + (i)), 0));
/* 16 dwords: ones where from's are less than those behind them */
#define LANES(i)                                                                                  \
    {                                                                                             \
        __m512i less = (__m512i)((I16)_mm512_loadu_si512(from + (i)) <                            \
                                 (I16)_mm512_loadu_si512(from + (i) + 4));                        \
        _mm512_storeu_si512(to + (i), _mm512_movm_epi32(_mm512_test_epi32_mask(less, less)));     \
    }
typedef int I16 __attribute__((vector_size(64)));
#define EIGHT(OP, i) OP(i) OP(i + 1) OP(i + 2) OP(i + 3) OP(i + 4) OP(i + 5) OP(i + 6) OP(i + 7)
#define MANY(OP, i) EIGHT(OP, i) EIGHT(OP, i + 8) EIGHT(OP, i + 16) EIGHT(OP, i + 24) EIGHT(OP, i + 32) EIGHT(OP, i + 40) EIGHT(OP, i + 48) EIGHT(OP, i + 56)
__attribute__((noinline)) void copy(__m128i *to, const __m128i *from)
{
    MANY(SHIFT, 0) LANES(64) LANES(68) LANES(72) MANY(SHIFT, 128) MANY(SHIFT, 192) MANY(SHIFT, 256) MANY(SHIFT, 320) MANY(SHIFT, 384)
}
int main()
{
    static __m128i from[448], to[448];
    int *f = (int *)from, *t = (int *)to, wrong = 0;
    for (int i = 0; i < 448 * 4; i++)
        f[i] = i * 7 + 1;
    copy(to, from);
    for (int i = 0; i < 448 * 4; i++) {
        int want = f[i];
        if (i / 4 >= 64 && i / 4 < 76)
            want = -1;
        else if (i / 4 >= 76 && i / 4 < 128)
            want = 0;
        wrong += t[i] != want;
    }
    printf("%d wrong\n", wrong);
}
