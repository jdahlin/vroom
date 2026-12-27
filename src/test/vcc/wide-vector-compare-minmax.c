/* vcc-requires: cpu-has=avx2 cpu-has=avx512f cpu-has=avx512bw */
/* Comparisons, minimum and maximum of every integer lane, in vectors of 16, 32
 * and 64 bytes, with AVX2 and with AVX-512: the unsigned comparisons and != are
 * the signed one with the sign bits flipped, the minimum and maximum one
 * instruction; a comparison through a cast has the cast's signedness. */
int printf(const char *, ...);
#ifdef __x86_64__
#define NOINLINE __attribute__((noinline))
#define SSE2 __attribute__((target("sse2")))
#define AVX2 __attribute__((target("avx2")))
#define AVX512 __attribute__((target("avx512f,avx512bw")))

static unsigned long long state = 88172645463325252ull;
static void fill(void *p, unsigned bytes)
{
    /* few values, so that lanes are often equal, and the extremes */
    static const unsigned char some[] = {0, 1, 0x7f, 0x80, 0xff};
    unsigned char *to = p;
    for (unsigned i = 0; i < bytes; i++) {
        state ^= state << 13, state ^= state >> 7, state ^= state << 17;
        to[i] = some[(state >> 32) % 5];
    }
}

#define CASE(NAME, TARGET, T, U, BYTES)                                        \
    typedef T v_##NAME __attribute__((vector_size(BYTES)));                    \
    typedef U u_##NAME __attribute__((vector_size(BYTES)));                    \
    NOINLINE TARGET static void ops_##NAME(                                    \
        v_##NAME *out, const v_##NAME *a, const v_##NAME *b)                   \
    {                                                                          \
        v_##NAME x = *a, y = *b;                                               \
        u_##NAME ux = (u_##NAME)x, uy = (u_##NAME)y;                           \
        out[0] = (v_##NAME)(x < y);                                            \
        out[1] = (v_##NAME)(x <= y);                                           \
        out[2] = (v_##NAME)(x > y);                                            \
        out[3] = (v_##NAME)(x >= y);                                           \
        out[4] = (v_##NAME)(x == y);                                           \
        out[5] = (v_##NAME)(x != y);                                           \
        out[6] = __builtin_elementwise_min(x, y);                              \
        out[7] = __builtin_elementwise_max(x, y);                              \
        out[8] = y ^ ((x ^ y) & (v_##NAME)(ux < uy));                          \
        out[9] = x ^ ((x ^ y) & (v_##NAME)(x < y));                            \
    }                                                                          \
    NOINLINE static int check_##NAME(void)                                     \
    {                                                                          \
        v_##NAME a, b, out[10];                                                \
        for (int round = 0; round < 40; round++) {                             \
            fill(&a, BYTES), fill(&b, BYTES);                                  \
            if (round & 1)                                                     \
                a[round % (BYTES / sizeof(T))] =                               \
                    b[round % (BYTES / sizeof(T))];                            \
            ops_##NAME(out, &a, &b);                                           \
            for (unsigned i = 0; i < BYTES / sizeof(T); i++) {                 \
                T x = a[i], y = b[i];                                          \
                T want[10] = {-(x < y),        -(x <= y),                      \
                              -(x > y),        -(x >= y),                      \
                              -(x == y),       -(x != y),                      \
                              x < y ? x : y,   x > y ? x : y,                  \
                              (U)x < (U)y ? x : y, x < y ? y : x};             \
                for (int k = 0; k < 10; k++)                                   \
                    if (out[k][i] != want[k]) {                                \
                        printf("%s: operation %d, lane %u\n", #NAME, k, i);    \
                        return 1;                                              \
                    }                                                          \
            }                                                                  \
        }                                                                      \
        return 0;                                                              \
    }

#define LANES(NAME, TARGET, BYTES)                                             \
    CASE(NAME##_i8, TARGET, signed char, unsigned char, BYTES)                 \
    CASE(NAME##_u8, TARGET, unsigned char, signed char, BYTES)                 \
    CASE(NAME##_i16, TARGET, short, unsigned short, BYTES)                     \
    CASE(NAME##_u16, TARGET, unsigned short, short, BYTES)                     \
    CASE(NAME##_i32, TARGET, int, unsigned, BYTES)                             \
    CASE(NAME##_u32, TARGET, unsigned, int, BYTES)                             \
    CASE(NAME##_i64, TARGET, long long, unsigned long long, BYTES)             \
    CASE(NAME##_u64, TARGET, unsigned long long, long long, BYTES)
#define CHECK(NAME)                                                            \
    (check_##NAME##_i8() | check_##NAME##_u8() | check_##NAME##_i16() |        \
     check_##NAME##_u16() | check_##NAME##_i32() | check_##NAME##_u32() |      \
     check_##NAME##_i64() | check_##NAME##_u64())

LANES(sse16, SSE2, 16)
LANES(avx16, AVX2, 16)
LANES(avx32, AVX2, 32)
LANES(avx64, AVX2, 64)
LANES(evex16, AVX512, 16)
LANES(evex32, AVX512, 32)
LANES(evex64, AVX512, 64)
#endif

int main(void)
{
#ifdef __x86_64__
    int bad = CHECK(sse16);
    if (__builtin_cpu_supports("avx2"))
        bad |= CHECK(avx16) | CHECK(avx32) | CHECK(avx64);
    if (__builtin_cpu_supports("avx512bw"))
        bad |= CHECK(evex16) | CHECK(evex32) | CHECK(evex64);
    printf("%d\n", bad);
    return bad;
#else
    printf("0\n");
    return 0;
#endif
}
