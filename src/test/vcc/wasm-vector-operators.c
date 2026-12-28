/* The operators of GNU's vector types, of 8 to 64 bytes, against the same on
 * each lane: with -msimd128 they are WebAssembly's instructions.
 * test/cxx/run/wasm-vector-operators.cpp is this as C++. */
/* vcc-requires: os=emscripten */
/* vcc-flags: -msimd128 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint64_t state = 88172645463325252u;
static int failures;

static uint64_t next(void)
{
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
}

static void expect(const void *got, const void *want, size_t size,
                   const char *what, const char *of)
{
    if (memcmp(got, want, size)) {
        printf("%s of %s\n", what, of);
        failures++;
    }
}

/* the vector's operator against the same on each lane */
#define EACH(V, T, N, name, vector, lane)                                      \
    {                                                                          \
        V got = vector;                                                        \
        T want[N];                                                             \
        for (int i = 0; i < (N); i++)                                          \
            want[i] = (T)(lane);                                               \
        expect(&got, want, sizeof want, name, #V);                             \
    }
#define COMPARE(V, M, T, N, op)                                                \
    {                                                                          \
        M got = (M)(x op y);                                                   \
        for (int i = 0; i < (N); i++)                                          \
            if (got[i] != (a[i] op b[i] ? -1 : 0)) {                           \
                printf("%s of %s\n", #op, #V);                                 \
                failures++;                                                    \
            }                                                                  \
    }
#define COMPARES(V, M, T, N)                                                   \
    COMPARE(V, M, T, N, ==)                                                    \
    COMPARE(V, M, T, N, !=)                                                    \
    COMPARE(V, M, T, N, <)                                                     \
    COMPARE(V, M, T, N, <=)                                                    \
    COMPARE(V, M, T, N, >)                                                     \
    COMPARE(V, M, T, N, >=)

#define INTEGERS(V, M, T, U, N)                                                \
    typedef T V __attribute__((vector_size(sizeof(T) * (N))));                 \
    static __attribute__((noinline)) void test_##V(V x, V y, int s)            \
    {                                                                          \
        T a[N], b[N];                                                          \
        const T k = (T)next();                                                 \
        memcpy(a, &x, sizeof a);                                               \
        memcpy(b, &y, sizeof b);                                               \
        s &= 8 * (int)sizeof(T) - 1;                                           \
        EACH(V, T, N, "+", x + y, (U)a[i] + (U)b[i])                           \
        EACH(V, T, N, "-", x - y, (U)a[i] - (U)b[i])                           \
        EACH(V, T, N, "*", x *y, (uint64_t)a[i] * (uint64_t)b[i])              \
        EACH(V, T, N, "&", x &y, a[i] & b[i])                                  \
        EACH(V, T, N, "|", x | y, a[i] | b[i])                                 \
        EACH(V, T, N, "^", x ^ y, a[i] ^ b[i])                                 \
        EACH(V, T, N, "&~", x & ~y, a[i] & ~b[i])                              \
        EACH(V, T, N, "~", ~x, ~a[i])                                          \
        EACH(V, T, N, "neg", -x, 0 - (U)a[i])                                  \
        EACH(V, T, N, "+k", x + k, (U)a[i] + (U)k)                             \
        EACH(V, T, N, "k-", k - x, (U)k - (U)a[i])                             \
        EACH(V, T, N, "<<", x << (T)s, (U)a[i] << s)                           \
        EACH(V, T, N, ">>", x >> (T)s, a[i] >> s)                              \
        EACH(V, T, N, "<<lane", x << (y & (T)(8 * sizeof(T) - 1)),             \
             (U)a[i] << (b[i] & (T)(8 * sizeof(T) - 1)))                       \
        EACH(V, T, N, "/", x / (y | (T)1),                                     \
             (T)-1 < (T)0 && (T)(b[i] | 1) == (T)-1 ? 0 - (U)a[i] : (U)(a[i] / (b[i] | 1)))    \
        EACH(V, T, N, "min", __builtin_elementwise_min(x, y),                  \
             a[i] < b[i] ? a[i] : b[i])                                        \
        EACH(V, T, N, "max", __builtin_elementwise_max(x, y),                  \
             a[i] > b[i] ? a[i] : b[i])                                        \
        EACH(V, T, N, "popcount", __builtin_elementwise_popcount(x),           \
             __builtin_popcountll((U)a[i]))                                    \
        {                                                                      \
            V sum = __builtin_elementwise_add_sat(x, y);                       \
            V left = __builtin_elementwise_sub_sat(x, y);                      \
            const T top = (T)-1 < (T)0 ? (T)((U)-1 >> 1) : (T)-1;              \
            const T low = (T)(-1 - top);                                       \
            for (int i = 0; i < (N); i++) {                                    \
                T want = 0;                                                    \
                if (__builtin_add_overflow(a[i], b[i], &want))                 \
                    want = b[i] < 0 ? low : top;                               \
                expect((T *)&sum + i, &want, sizeof want, "add_sat", #V);      \
                if (__builtin_sub_overflow(a[i], b[i], &want))                 \
                    want = b[i] < 0 ? top : low;                               \
                expect((T *)&left + i, &want, sizeof want, "sub_sat", #V);     \
            }                                                                  \
        }                                                                      \
        COMPARES(V, M, T, N)                                                   \
    }

#define FLOATS(V, M, T, N)                                                     \
    typedef T V __attribute__((vector_size(sizeof(T) * (N))));                 \
    static __attribute__((noinline)) void test_##V(V x, V y, int s)            \
    {                                                                          \
        T a[N], b[N];                                                          \
        const T k = (T)s;                                                      \
        memcpy(a, &x, sizeof a);                                               \
        memcpy(b, &y, sizeof b);                                               \
        EACH(V, T, N, "+", x + y, a[i] + b[i])                                 \
        EACH(V, T, N, "-", x - y, a[i] - b[i])                                 \
        EACH(V, T, N, "*", x *y, a[i] * b[i])                                  \
        EACH(V, T, N, "/", x / (y * y + k * k + 1),                            \
             a[i] / (b[i] * b[i] + k * k + 1))                                 \
        EACH(V, T, N, "neg", -x, -a[i])                                        \
        EACH(V, T, N, "k*", k * x, k * a[i])                                   \
        COMPARES(V, M, T, N)                                                   \
    }

#define SIZES(X, name, mask, T, U, lanes)                                      \
    X(name##8, mask##8, T, U, lanes)                                           \
    X(name##16, mask##16, T, U, 2 * lanes)                                     \
    X(name##32, mask##32, T, U, 4 * lanes)                                     \
    X(name##64, mask##64, T, U, 8 * lanes)
SIZES(INTEGERS, sb, sb, int8_t, uint8_t, 8)
SIZES(INTEGERS, sh, sh, int16_t, uint16_t, 4)
SIZES(INTEGERS, sw, sw, int32_t, uint32_t, 2)
SIZES(INTEGERS, sl, sl, int64_t, uint64_t, 1)
SIZES(INTEGERS, ub, sb, uint8_t, uint8_t, 8)
SIZES(INTEGERS, uh, sh, uint16_t, uint16_t, 4)
SIZES(INTEGERS, uw, sw, uint32_t, uint32_t, 2)
SIZES(INTEGERS, ul, sl, uint64_t, uint64_t, 1)
FLOATS(f8, sw8, float, 2)
FLOATS(f16, sw16, float, 4)
FLOATS(f32, sw32, float, 8)
FLOATS(f64, sw64, float, 16)
FLOATS(d16, sl16, double, 2)
FLOATS(d32, sl32, double, 4)
FLOATS(d64, sl64, double, 8)

/* ---- conversions and shuffles ---- */

#define CONVERT(from, F, to, T, N)                                             \
    {                                                                          \
        from x;                                                                \
        F a[N];                                                                \
        for (int i = 0; i < (N); i++)                                          \
            a[i] = (F)(int32_t)(next() >> 38) / 3;                             \
        memcpy(&x, a, sizeof a);                                               \
        to got = __builtin_convertvector(x, to);                               \
        T want[N];                                                             \
        for (int i = 0; i < (N); i++)                                          \
            want[i] = (T)a[i];                                                 \
        expect(&got, want, sizeof want, #from, #to);                           \
    }

static __attribute__((noinline)) void conversions(void)
{
    CONVERT(sb8, int8_t, sh16, int16_t, 8)
    CONVERT(ub8, uint8_t, uh16, uint16_t, 8)
    CONVERT(ub8, uint8_t, uw32, uint32_t, 8)
    CONVERT(ub16, uint8_t, f64, float, 16)
    CONVERT(sh16, int16_t, sb8, int8_t, 8)
    CONVERT(uw16, uint32_t, uh8, uint16_t, 4)
    CONVERT(sw16, int32_t, f16, float, 4)
    CONVERT(uw16, uint32_t, f16, float, 4)
    CONVERT(f16, float, sw16, int32_t, 4)
    CONVERT(f16, float, d32, double, 4)
    CONVERT(d16, double, f8, float, 2)
    CONVERT(sw8, int32_t, d16, double, 2)
    CONVERT(sl16, int64_t, d16, double, 2)
    CONVERT(d16, double, sl16, int64_t, 2)
}

#define SHUFFLE(V, T, R, N, M, ...)                                            \
    {                                                                          \
        static const int from[M] = {__VA_ARGS__};                              \
        V x, y;                                                                \
        T a[2 * (N)];                                                          \
        for (int i = 0; i < 2 * (N); i++)                                      \
            a[i] = (T)next();                                                  \
        memcpy(&x, a, sizeof x);                                               \
        memcpy(&y, a + (N), sizeof y);                                         \
        R got = __builtin_shufflevector(x, y, __VA_ARGS__);                    \
        T want[M];                                                             \
        for (int i = 0; i < (M); i++)                                          \
            want[i] = a[from[i]];                                              \
        expect(&got, want, sizeof want, "shuffle", #V " to " #R);              \
    }

static __attribute__((noinline)) void shuffles(void)
{
    SHUFFLE(uw16, uint32_t, uw16, 4, 4, 0, 4, 1, 5)
    SHUFFLE(uw16, uint32_t, uw16, 4, 4, 3, 2, 1, 0)
    SHUFFLE(uh16, uint16_t, uh8, 8, 4, 4, 5, 6, 7)
    SHUFFLE(uh16, uint16_t, uh8, 8, 4, 1, 9, 3, 15)
    SHUFFLE(uh8, uint16_t, uh16, 4, 8, 0, 1, 2, 3, 4, 5, 6, 7)
    SHUFFLE(uw16, uint32_t, uw32, 4, 8, 7, 0, 6, 1, 5, 2, 4, 3)
    SHUFFLE(uw32, uint32_t, uw16, 8, 4, 0, 5, 10, 15)
    SHUFFLE(ul32, uint64_t, ul32, 4, 4, 6, 1, 4, 3)
    SHUFFLE(ub16, uint8_t, ub8, 16, 8, 0, 2, 4, 6, 8, 10, 12, 14)
}

/* ---- halves of a vector, taken lane by lane, and a scalar in every lane ---- */

static __attribute__((noinline)) sw16 product_high(sh16 x, sh16 y)
{
    const sh8 a = {x[4], x[5], x[6], x[7]}, b = {y[4], y[5], y[6], y[7]};
    return __builtin_convertvector(a, sw16) * __builtin_convertvector(b, sw16);
}

static __attribute__((noinline)) ub16 every(uint8_t v)
{
    const ub16 made = {v, v, v, v, v, v, v, v, v, v, v, v, v, v, v, v};
    return made;
}

static void rebuilt(void)
{
    const sh16 x = {1, 2, 3, 4, -300, 32767, -32768, 7},
               y = {9, 9, 9, 9, 500, 32767, -32768, -1};
    const int32_t want[4] = {-150000, 1073676289, 1073741824, -7};
    const sw16 got = product_high(x, y);
    expect(&got, want, sizeof want, "product_high", "sh16");
    const ub16 all = every(0xa5);
    uint8_t bytes[16];
    memset(bytes, 0xa5, sizeof bytes);
    expect(&all, bytes, sizeof bytes, "every", "ub16");
}

/* random lanes, and every fourth time ones at the ends of their range */
#define RUN(V)                                                          \
    for (int round = 0; round < 24; round++) {                                 \
        uint64_t bits[2][8];                                                   \
        V x, y;                                                                \
        for (int i = 0; i < 16; i++) {                                         \
            bits[i / 8][i % 8] = next();                                       \
            if (round % 4 == 1)                                                \
                bits[i / 8][i % 8] &= 0x80ff7f0180008000u;                     \
            if (round % 4 == 2)                                                \
                bits[i / 8][i % 8] |= 0x7fffffff7fff7f7fu;                     \
        }                                                                      \
        memcpy(&x, bits[0], sizeof x);                                         \
        memcpy(&y, bits[1], sizeof y);                                         \
        if (round % 4 == 3)                                                    \
            y = x;                                                             \
        test_##V(x, y, (int)(next() % 64));                              \
    }
#define RUN_FLOAT(V, T, N)                                                     \
    for (int round = 0; round < 24; round++) {                                 \
        T a[2][N];                                                             \
        V x, y;                                                                \
        for (int i = 0; i < 2 * (N); i++)                                      \
            a[i / (N)][i % (N)] = (T)((int)(next() % 4001) - 2000) / 16;       \
        memcpy(&x, a[0], sizeof x);                                            \
        memcpy(&y, a[round % 4 != 3], sizeof y);                               \
        test_##V(x, y, (int)(next() % 64));                                    \
    }
#define RUN_ALL(name)                                                          \
    RUN(name##8) RUN(name##16) RUN(name##32) RUN(name##64)

int main(void)
{
    RUN_ALL(sb)
    RUN_ALL(sh)
    RUN_ALL(sw)
    RUN_ALL(sl)
    RUN_ALL(ub)
    RUN_ALL(uh)
    RUN_ALL(uw)
    RUN_ALL(ul)
    RUN_FLOAT(f8, float, 2)
    RUN_FLOAT(f16, float, 4)
    RUN_FLOAT(f32, float, 8)
    RUN_FLOAT(f64, float, 16)
    RUN_FLOAT(d16, double, 2)
    RUN_FLOAT(d64, double, 8)
    conversions();
    shuffles();
    rebuilt();
    if (!failures)
        puts("ok");
    return failures != 0;
}
