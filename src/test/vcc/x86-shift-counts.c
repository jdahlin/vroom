/* SSE2's shifts of every lane by one count: constant, not constant, and known
   only after inlining; none, within the lane, at its width, past it, past a
   byte and negative (then no bit is left, or the sign alone) */
#if defined __x86_64__
#include <emmintrin.h>
#include <string.h>

static int differs(__m128i got, const void *want)
{
    return memcmp(&got, want, 16) != 0;
}

#define LANES(NAME, LANE, COUNT, SHIFT, OUTSIDE)                               \
    static int NAME(__m128i v, int by, __m128i constant)                       \
    {                                                                          \
        LANE lanes[COUNT];                                                     \
        volatile int hidden = by;                                              \
        memcpy(lanes, &v, 16);                                                 \
        for (int i = 0; i < COUNT; i++) {                                      \
            LANE x = lanes[i];                                                 \
            int inside = by >= 0 && by < (int)(8 * sizeof(LANE));              \
            lanes[i] = (LANE)(OUTSIDE);                                        \
            if (inside)                                                        \
                lanes[i] = (LANE)(SHIFT);                                      \
        }                                                                      \
        return differs(constant, lanes) + differs(NAME##_by(v, hidden), lanes); \
    }
#define SHIFT(NAME, INTRINSIC)                                                 \
    static __m128i NAME##_by(__m128i v, int by) { return INTRINSIC(v, by); }

SHIFT(left16, _mm_slli_epi16)
SHIFT(left32, _mm_slli_epi32)
SHIFT(left64, _mm_slli_epi64)
SHIFT(right16, _mm_srli_epi16)
SHIFT(right32, _mm_srli_epi32)
SHIFT(right64, _mm_srli_epi64)
SHIFT(signed16, _mm_srai_epi16)
SHIFT(signed32, _mm_srai_epi32)
LANES(left16, unsigned short, 8, x << by, 0)
LANES(left32, unsigned, 4, x << by, 0)
LANES(left64, unsigned long long, 2, x << by, 0)
LANES(right16, unsigned short, 8, x >> by, 0)
LANES(right32, unsigned, 4, x >> by, 0)
LANES(right64, unsigned long long, 2, x >> by, 0)
LANES(signed16, short, 8, x >> by, x < 0 ? -1 : 0)
LANES(signed32, int, 4, x >> by, x < 0 ? -1 : 0)

#define EACH(BY)                                                               \
    bad += left16(v, BY, _mm_slli_epi16(v, BY)) +                              \
           left32(v, BY, _mm_slli_epi32(v, BY)) +                              \
           left64(v, BY, _mm_slli_epi64(v, BY)) +                              \
           right16(v, BY, _mm_srli_epi16(v, BY)) +                             \
           right32(v, BY, _mm_srli_epi32(v, BY)) +                             \
           right64(v, BY, _mm_srli_epi64(v, BY)) +                             \
           signed16(v, BY, _mm_srai_epi16(v, BY)) +                            \
           signed32(v, BY, _mm_srai_epi32(v, BY));

int main(void)
{
    volatile __m128i held =
        _mm_set_epi32((int)0x89abcdef, 0x01234567, (int)0xfedcba98, 0x7f80ff01);
    __m128i v = held;
    int bad = 0;
    EACH(0)
    EACH(1)
    EACH(15)
    EACH(16)
    EACH(31)
    EACH(32)
    EACH(63)
    EACH(64)
    EACH(255)
    EACH(256)
    EACH(257)
    EACH(-1)
    return bad;
}
#else
int main(void) { return 0; }
#endif
