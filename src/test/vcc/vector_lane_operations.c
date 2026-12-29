/* __builtin_elementwise_min, _max, _add_sat and _sub_sat of vectors of 16, 32 and 64 bytes, each
   lane against the same operation of scalars: x86-64 has one instruction for some of them. */
#include <stdio.h>
#include <string.h>

static unsigned next_random(void)
{
    static unsigned state = 12345;
    state = state * 1103515245 + 12345;
    return state >> 8;
}

#define CHECK(NAME, LANE, SIZE)                                                \
    typedef LANE NAME##_vector __attribute__((vector_size(SIZE)));             \
    __attribute__((noinline)) static void NAME##_apply(                        \
        NAME##_vector *out, const NAME##_vector *a, const NAME##_vector *b)    \
    {                                                                          \
        out[0] = __builtin_elementwise_min(*a, *b);                            \
        out[1] = __builtin_elementwise_max(*a, *b);                            \
        out[2] = __builtin_elementwise_add_sat(*a, *b);                        \
        out[3] = __builtin_elementwise_sub_sat(*a, *b);                        \
    }                                                                          \
    static int NAME(void)                                                      \
    {                                                                          \
        enum { LANES = SIZE / sizeof(LANE) };                                  \
        const long long low = (LANE)-1 < 0 ? -(1ll << (8 * sizeof(LANE) - 1))  \
                                           : 0;                                \
        const long long high = low + (1ll << (8 * sizeof(LANE))) - 1;          \
        int wrong = 0;                                                         \
        for (int round = 0; round < 500; round++) {                            \
            NAME##_vector a, b, out[4];                                        \
            for (int i = 0; i < LANES; i++) {                                  \
                a[i] = (LANE)next_random();                                    \
                b[i] = (LANE)next_random();                                    \
                if (next_random() % 4 == 0)                                    \
                    a[i] = (LANE)(next_random() % 2 ? low : high);             \
                if (next_random() % 4 == 0)                                    \
                    b[i] = (LANE)(next_random() % 2 ? low : high);             \
            }                                                                  \
            NAME##_apply(out, &a, &b);                                         \
            for (int i = 0; i < LANES; i++) {                                  \
                const long long x = a[i], y = b[i];                            \
                long long sum = x + y, difference = x - y;                     \
                sum = sum > high ? high : sum < low ? low : sum;               \
                difference = difference > high  ? high                         \
                             : difference < low ? low                          \
                                                : difference;                  \
                wrong += out[0][i] != (LANE)(x < y ? x : y);                   \
                wrong += out[1][i] != (LANE)(x > y ? x : y);                   \
                wrong += out[2][i] != (LANE)sum;                               \
                wrong += out[3][i] != (LANE)difference;                        \
            }                                                                  \
        }                                                                      \
        return wrong;                                                          \
    }

#define SIZES(NAME, LANE)                                                      \
    CHECK(NAME##_16, LANE, 16)                                                 \
    CHECK(NAME##_32, LANE, 32)                                                 \
    CHECK(NAME##_64, LANE, 64)

SIZES(signed_bytes, signed char)
SIZES(unsigned_bytes, unsigned char)
SIZES(signed_words, short)
SIZES(unsigned_words, unsigned short)
SIZES(signed_dwords, int)
SIZES(unsigned_dwords, unsigned)

#ifdef __x86_64__
#include <immintrin.h>
/* the counts of zeros of 0 are the width, as the instructions' */
__attribute__((noinline, target("lzcnt,bmi,bmi2"))) static int counts(void)
{
    volatile unsigned long long wide[] = {0, 1, 1ull << 63, 0xff00, ~0ull};
    int sum = 0;
    for (int i = 0; i < 5; i++) {
        const unsigned long long x = wide[i];
        sum = sum * 3 + (int)_lzcnt_u64(x);
        sum = sum * 3 + (int)_tzcnt_u64(x);
        sum = sum * 3 + (int)_lzcnt_u32((unsigned)x);
        sum = sum * 3 + (int)_tzcnt_u32((unsigned)x);
        sum = sum * 3 + __lzcnt16((unsigned short)x);
        sum = sum * 3 + _tzcnt_u16((unsigned short)x);
        sum = sum * 3 + (int)(_bzhi_u64(x, 12) % 1000);
        sum = sum * 3 + (int)_bzhi_u32((unsigned)x, 40) % 1000;
        sum %= 1000003;
    }
    return sum;
}
__attribute__((noinline, target("avx2"))) static int rotated(void)
{
    signed char bytes[32];
    int sum = 0;
    __m256i a, b;
    for (int i = 0; i < 32; i++)
        bytes[i] = (signed char)(3 * i + 1);
    memcpy(&a, bytes, 32);
    b = _mm256_add_epi8(a, _mm256_set1_epi8(100));
    a = _mm256_alignr_epi8(a, b, 5);
    b = _mm256_alignr_epi8(a, b, 20);
    a = _mm256_xor_si256(a, _mm256_alignr_epi8(a, b, 40));
    memcpy(bytes, &a, 32);
    for (int i = 0; i < 32; i++)
        sum = (sum * 31 + bytes[i]) % 1000003;
    memcpy(bytes, &b, 32);
    for (int i = 0; i < 32; i++)
        sum = (sum * 31 + bytes[i]) % 1000003;
    return sum;
}
#endif

int main(void)
{
#define PRINT(NAME) printf(#NAME " %d %d %d\n", NAME##_16(), NAME##_32(), NAME##_64());
    PRINT(signed_bytes)
    PRINT(unsigned_bytes)
    PRINT(signed_words)
    PRINT(unsigned_words)
    PRINT(signed_dwords)
    PRINT(unsigned_dwords)
#ifdef __x86_64__
    if (__builtin_cpu_supports("lzcnt") && __builtin_cpu_supports("bmi2"))
        printf("%d\n", counts());
    if (__builtin_cpu_supports("avx2"))
        printf("%d\n", rotated());
#endif
    return 0;
}
