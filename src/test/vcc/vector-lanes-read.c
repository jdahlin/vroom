/* every lane of every vector of 16 bytes read and written alone, from a parameter, a sum and a vector in
   memory, as itself and as wider integers: against the bytes in memory */
#include <stdio.h>
#include <string.h>

static int failures;

#define LANES(T, N, NAME)                                                                          \
    typedef T NAME __attribute__((vector_size(16)));                                               \
    static const unsigned char NAME##_bytes[16] = {0x81, 0x12, 0xf3, 0x34, 0x95, 0x56, 0x77, 0xf8, \
                                                   0x19, 0xea, 0x3b, 0xdc, 0x5d, 0xbe, 0x7f, 0xa0};\
    static void NAME##_check(int lane, T got, long long wide, const NAME *put, T x)                \
    {                                                                                              \
        T want[N], now[N];                                                                         \
        memcpy(want, NAME##_bytes, 16);                                                            \
        memcpy(now, put, 16);                                                                      \
        if (got != want[lane] || wide != (long long)want[lane]) {                                  \
            printf(#NAME ": lane %d read\n", lane);                                                \
            failures++;                                                                            \
        }                                                                                          \
        want[lane] = x;                                                                            \
        if (memcmp(want, now, 16)) {                                                               \
            printf(#NAME ": lane %d written\n", lane);                                             \
            failures++;                                                                            \
        }                                                                                          \
    }
#define LANE(NAME, T, K)                                                                           \
    __attribute__((noinline)) static T NAME##_get##K(NAME a) { return a[K]; }                      \
    __attribute__((noinline)) static long long NAME##_wide##K(NAME a) { return a[K]; }             \
    __attribute__((noinline)) static NAME NAME##_put##K(NAME a, T x) { a[K] = x; return a; }       \
    __attribute__((noinline)) static T NAME##_part##K(const NAME *a) { NAME b = *a; NAME c = b + b; return c[K] - b[K]; }
#define TRY(NAME, T, K)                                                                            \
    {                                                                                              \
        NAME v, p;                                                                                 \
        memcpy(&v, NAME##_bytes, 16);                                                              \
        p = NAME##_put##K(v, (T)0x5a);                                                             \
        NAME##_check(K, NAME##_get##K(v), NAME##_wide##K(v), &p, (T)0x5a);                         \
        if (NAME##_part##K(&v) != v[K]) {                                                          \
            printf(#NAME ": lane %d of a sum\n", K);                                               \
            failures++;                                                                            \
        }                                                                                          \
    }
#define TWO(DO, NAME, T) DO(NAME, T, 0) DO(NAME, T, 1)
#define FOUR(DO, NAME, T) TWO(DO, NAME, T) DO(NAME, T, 2) DO(NAME, T, 3)
#define EIGHT(DO, NAME, T) FOUR(DO, NAME, T) DO(NAME, T, 4) DO(NAME, T, 5) DO(NAME, T, 6) DO(NAME, T, 7)
#define SIXTEEN(DO, NAME, T)                                                                       \
    EIGHT(DO, NAME, T) DO(NAME, T, 8) DO(NAME, T, 9) DO(NAME, T, 10) DO(NAME, T, 11)               \
    DO(NAME, T, 12) DO(NAME, T, 13) DO(NAME, T, 14) DO(NAME, T, 15)

LANES(signed char, 16, s8)
LANES(unsigned char, 16, u8)
LANES(short, 8, s16)
LANES(unsigned short, 8, u16)
LANES(int, 4, s32)
LANES(unsigned, 4, u32)
LANES(long long, 2, s64)
LANES(unsigned long long, 2, u64)
SIXTEEN(LANE, s8, signed char)
SIXTEEN(LANE, u8, unsigned char)
EIGHT(LANE, s16, short)
EIGHT(LANE, u16, unsigned short)
FOUR(LANE, s32, int)
FOUR(LANE, u32, unsigned)
TWO(LANE, s64, long long)
TWO(LANE, u64, unsigned long long)

/* a struct that is copied whole, and read by its fields */
struct record {
    int a;
    short b;
    signed char c, d;
    unsigned e;
    unsigned char f[4];
};
__attribute__((noinline)) static long long fields(const struct record *p)
{
    struct record r = *p;
    return r.a + 3ll * r.b + 5ll * r.c + 7ll * r.d + 11ll * r.e + 13ll * r.f[0] + 17ll * r.f[3];
}

int main(void)
{
    SIXTEEN(TRY, s8, signed char)
    SIXTEEN(TRY, u8, unsigned char)
    EIGHT(TRY, s16, short)
    EIGHT(TRY, u16, unsigned short)
    FOUR(TRY, s32, int)
    FOUR(TRY, u32, unsigned)
    TWO(TRY, s64, long long)
    TWO(TRY, u64, unsigned long long)
    struct record r = {-5, -300, -7, 9, 4000000000u, {250, 1, 2, 200}};
    if (fields(&r) != -5 - 900 - 35 + 63 + 44000000000ll + 3250 + 3400) {
        printf("fields\n");
        failures++;
    }
    return failures != 0;
}
