/* cxx-run-flags: -std=c++20 -fsema2 -fexceptions */
/* cxx-run-requires: cpu=x86_64, os!=windows */
/* [ext:gnu_float128] __float128: its rank over long double, operators,
   conversions, the calling convention in vector registers, va_arg,
   exceptions; the program returns the line of the first wrong value */
#include <stdarg.h>

extern "C" int printf(const char *, ...);

int failed;
#define CHECK(condition)                                                       \
    do {                                                                       \
        if (!(condition) && !failed)                                           \
            failed = __LINE__;                                                 \
    } while (0)

using quad = __float128;

quad g_third = (quad)1 / 3;
quad g_tenth = 0.1L;
struct Q {
    quad a;
};
struct Q2 {
    quad a, b;
};
Q2 g_pair = {1, 2.5};

quad add(quad a, quad b) { return a + b; }
Q2 make(quad a, Q q) { return {a, q.a * 3}; }
quad sum(int n, ...)
{
    va_list ap;
    va_start(ap, n);
    quad s = 0;
    for (int i = 0; i < n; i++) {
        s += va_arg(ap, quad);
        s += va_arg(ap, int);
        s += va_arg(ap, Q2).b;
    }
    va_end(ap);
    return s;
}
static_assert(sizeof(1.0L + quad(1)) == sizeof(quad));
template <class A, class B> constexpr bool same = false;
template <class A> constexpr bool same<A, A> = true;
static_assert(same<decltype(quad(1) + 1.0L), quad>);
static_assert(same<decltype(true ? quad(1) : 1.0L), quad>);
static_assert(same<decltype(quad(1) * 2.0), quad>);

void operators()
{
    quad x = 7, y = 2, z = 0;
    CHECK(x + y == 9 && x - y == 5 && x * y == 14 && x / y == 3.5);
    CHECK(-x == -7 && +x == 7);
    x += 1;
    CHECK(x == 8);
    CHECK(x++ == 8 && x == 9 && --x == 8);
    quad nan = z / z;
    CHECK(x > y && x >= y && !(x < y) && !(x <= y) && x != y);
    CHECK(!(nan < y) && !(nan >= y) && !(nan == nan) && nan != nan);
    CHECK((bool)x && !(bool)z && !(bool)-z && (bool)nan);
    CHECK((x > 0 ? x : y) == 8 && add(x, y) == 10);
}

void conversions()
{
    quad m = -123.9, big = 1e19L;
    CHECK((int)m == -123 && (unsigned)-m == 123u && (long long)m == -123);
    CHECK((unsigned long long)big == 10000000000000000000ull);
    CHECK((signed char)m == -123 && (bool)m);
    CHECK((quad)-5 == -5 && (quad)4000000000u == 4000000000.0);
    CHECK((quad)-1234567890123LL == -1234567890123.0);
    CHECK((quad)(~0ull - 2047) == 18446744073709549568.0L);
    CHECK((quad)1.25f == 1.25 && (quad)-2.5 == -2.5 && (quad)2.5L == 2.5);
    CHECK((double)g_tenth == 0.1 && (float)g_tenth == 0.1f);
    CHECK((long double)g_third == 1.0L / 3);
    CHECK(g_third != (quad)(1.0L / 3));
    __int128 wide = (__int128)1 << 100;
    CHECK((quad)wide == 1267650600228229401496703205376.0);
    CHECK((__int128)(quad)wide == wide);
}

void objects()
{
    CHECK(g_pair.a == 1 && g_pair.b == 2.5);
    Q2 made = make(g_third, Q{2});
    CHECK(made.a == g_third && made.b == 6);
    CHECK(sum(3, quad(1), 2, g_pair, quad(1), 2, g_pair, quad(1), 2,
              g_pair) == 16.5);
    try {
        throw g_third;
    } catch (quad v) {
        CHECK(v == g_third);
    }
}

/* [ext:clang_bit_cast] the quad word's bytes, both ways */
struct Words {
    unsigned long long low, high;
};
void bits()
{
    volatile quad x = -3;
    Words w = __builtin_bit_cast(Words, (quad)x);
    CHECK(w.low == 0 && w.high == 0xc000800000000000ull);
    CHECK(__builtin_bit_cast(quad, w) == -3);
    CHECK(__builtin_issignaling(x) == 0 && __builtin_isfpclass((quad)x, 0x8));
}

int main()
{
    bits();
    operators();
    conversions();
    objects();
    printf("%d %d\n", failed, (int)sizeof(Q2));
    return failed != 0;
}
