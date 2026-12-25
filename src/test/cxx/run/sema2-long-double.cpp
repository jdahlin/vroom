/* cxx-run-flags: -std=c++20 -fsema2 -fexceptions */
/* cxx-run-requires: os!=windows */
/* [basic.fundamental]/12 long double, x87's 80 bits, binary128 or double by
   target: constants, static objects, operators, conversions, the calling
   convention, va_arg, exceptions; the program returns the line of the first
   wrong value */
#include <stdarg.h>

extern "C" int printf(const char *, ...);

int failed;
#define CHECK(condition)                                                       \
    do {                                                                       \
        if (!(condition) && !failed)                                           \
            failed = __LINE__;                                                 \
    } while (0)

enum E : unsigned { three = 3 };

long double g_half = 1.5L;
long double g_negative_zero = -0.0L;
long double g_tenth = 0.1L;
constexpr long double third_more(long double a) { return a / 4 + 1; }
long double g_folded = third_more(10);
constexpr long double k_two = 2;
struct S {
    long double a;
};
struct T {
    char c;
    long double a;
    int i;
};
struct U {
    long double a, b;
};
union V {
    long double a;
    double d;
};
union W {
    long double a;
    long double b;
};
V tripled(V v)
{
    v.a = v.a * 3;
    return v;
}
W doubled(W w) { return {w.a * 2}; }
T g_t = {1, 2.5L, 3};
long double g_array[3] = {1, 2, 3};

long double add(long double a, long double b) { return a + b; }
S make_s(long double a) { return S{a}; }
U make_u(long double a)
{
    U u{a, a * 2};
    return u;
}
T make_t(long double a) { return T{4, a, 5}; }
long double takes(S s, U u, T t, int x, double d, long double y)
{
    return s.a + u.b + t.a + x + d + y;
}
long double sum(int n, ...)
{
    va_list ap;
    va_start(ap, n);
    long double s = 0;
    for (int i = 0; i < n; i++) {
        s += va_arg(ap, long double);
        s += va_arg(ap, int);
        s += va_arg(ap, U).b;
    }
    va_end(ap);
    return s;
}
volatile long double g_volatile = 2;

int sign(long double v) { return __builtin_signbit((double)v) != 0; }

void operators()
{
    long double a = 7, b = 2, c = a, z = 0;
    CHECK(a + b == 9);
    CHECK(a - b == 5);
    CHECK(a * b == 14);
    CHECK(a / b == 3.5L);
    CHECK(-a == -7);
    CHECK(+a == 7);
    CHECK(!sign(z) && sign(-z) && sign(-0.0L));
    c += b;
    CHECK(c == 9);
    c -= 1;
    CHECK(c == 8);
    c *= 3;
    CHECK(c == 24);
    c /= 6;
    CHECK(c == 4);
    CHECK(++c == 5);
    CHECK(c++ == 5);
    CHECK(c == 6);
    CHECK(--c == 5);
    CHECK(c-- == 5);
    CHECK(c == 4);
    int i = 4;
    i += 2.5L;
    CHECK(i == 6);
    double d = 1;
    d += 2.5L;
    CHECK(d == 3.5);
    CHECK((i < 0 ? a : b) == 2);
    CHECK((i < 0 ? i : b) == 2);
    g_volatile = a;
    g_volatile += 1;
    CHECK(g_volatile == 8);
}

void comparisons()
{
    long double a = 7, b = 2, z = 0;
    long double nan = a, inf = a;
    nan = z / z;
    inf = a / z;
    CHECK(a > b && !(a < b) && a >= b && !(a <= b) && a != b && !(a == b));
    CHECK(!(nan < b) && !(nan > b) && !(nan <= b) && !(nan >= b));
    CHECK(!(nan == nan) && nan != nan);
    CHECK(inf > a && -inf < a);
    CHECK((bool)a && !(bool)z && !(bool)-z && (bool)nan && !!a);
}

void conversions()
{
    long double m = 3000000000.75L, mm = -123.9L, big = 18000000000000000000.0L;
    CHECK((int)mm == -123);
    CHECK((unsigned)m == 3000000000u);
    CHECK((long long)-m == -3000000000LL);
    CHECK((unsigned long long)big == 18000000000000000000ull);
    CHECK((signed char)mm == -123);
    CHECK((short)mm == -123);
    CHECK((unsigned short)-mm == 123);
    CHECK((int)(E)(3.5L) == 3);
    CHECK((bool)mm);
    CHECK((float)g_half == 1.5f);
    CHECK((double)g_tenth == 0.1);
    int i = -5;
    unsigned u = 4000000000u;
    long long ll = -1234567890123LL;
    unsigned long long ull = ~0ull - 2047;
    CHECK((long double)i == -5);
    CHECK((long double)u == 4000000000.0L);
    CHECK((long double)ll == -1234567890123.0L);
    CHECK((long double)ull == 18446744073709549568.0L);
    CHECK((long double)(char)3 == 3);
    CHECK((long double)(short)-30000 == -30000);
    CHECK((long double)(unsigned short)60000 == 60000);
    CHECK((long double)true == 1);
    CHECK((long double)three == 3);
    CHECK((long double)1.25f == 1.25L);
    CHECK((long double)-2.5 == -2.5L);
#ifdef __SIZEOF_INT128__
    __int128 big128 = (__int128)1 << 100;
    CHECK((long double)big128 == 1267650600228229401496703205376.0L);
    CHECK((__int128)(long double)big128 == big128);
    CHECK((unsigned __int128)(long double)big128 == (unsigned __int128)big128);
#endif
}

void objects()
{
    long double a = 7, b = 2;
    CHECK(g_half == 1.5L && sign(g_negative_zero) && g_negative_zero == 0);
    CHECK((double)g_tenth == 0.1 && g_folded == 3.5L && k_two * a == 14);
    const long double &r = three;
    CHECK(r == 3);
    long double &&rr = a + b;
    CHECK(rr == 9);
    CHECK(g_t.c == 1 && g_t.a == 2.5L && g_t.i == 3);
    CHECK(g_array[0] + g_array[1] + g_array[2] == 6);
    g_array[1] *= 4;
    CHECK(g_array[1] == 8);
    CHECK(add(a, b) == 9);
    CHECK(make_s(a).a == 7);
    U u = make_u(a);
    CHECK(u.a == 7 && u.b == 14);
    T t = make_t(a);
    CHECK(t.c == 4 && t.a == 7 && t.i == 5);
    CHECK(takes(make_s(a), u, t, 1, 2.0, 3) == 34);
    CHECK(sum(3, 1.0L, 2, u, 1.0L, 2, u, 1.0L, 2, u) == 51);
    CHECK(tripled(V{4}).a == 12 && doubled(W{4}).a == 8);
    long double *p = new long double(3.5L);
    long double *pa = new long double[2];
    pa[0] = 1;
    pa[1] = *p;
    CHECK(pa[0] + pa[1] == 4.5L);
    delete p;
    delete[] pa;
    auto lambda = [a, &b](long double k) { return a * b + k; };
    CHECK(lambda(1) == 15);
    try {
        throw a;
    } catch (long double v) {
        CHECK(v == 7);
    }
    try {
        throw U{a, b};
    } catch (const U &v) {
        CHECK(v.b == 2);
    }
    static long double once = add(a, b);
    CHECK(once == 9);
    long double braced{2};
    CHECK(braced + long(braced) == 4);
}

constexpr bool k_nan = __builtin_isnan(__builtin_nanl(""));
constexpr bool k_inf = __builtin_isinf(__builtin_infl());
constexpr bool k_negative = __builtin_signbit(-0.0L);
constexpr bool k_ordered = __builtin_isgreater(2.0L, 1.0L);
constexpr bool k_unordered = __builtin_isunordered(__builtin_nanl(""), 1.0L);
constexpr long double k_three = __builtin_fabsl(-3.0L);
constexpr long double k_minus = __builtin_copysignl(3.0L, -0.0L);
static_assert(k_nan && k_inf && k_negative && k_ordered && k_unordered);
static_assert(k_three == 3 && k_minus == -3);
static_assert(__builtin_fpclassify(1, 2, 3, 4, 5, __builtin_infl()) == 2);
static_assert(__builtin_copysign(2.0, -1.0) == -2.0);
long double g_copied = __builtin_copysignl(1.5L, -0.0L);
long double g_huge = __builtin_huge_vall();

/* the classification and sign builtins of values known at run time */
void builtins()
{
    volatile long double zero = 0;
    long double x = -2.5L + zero, z = zero, nan = z / z, inf = 1 / z;
    CHECK(g_copied == -1.5L && g_huge == inf);
    CHECK(__builtin_fabsl(x) == 2.5L && __builtin_copysignl(3, x) == -3);
    CHECK(__builtin_copysignl(x, 1.0L) == 2.5L);
    CHECK(__builtin_copysignl(inf, -z) == -inf);
    CHECK(__builtin_signbit(x) && __builtin_signbitl(x));
    CHECK(!__builtin_signbit(z) && __builtin_signbit(-z));
    CHECK(__builtin_isnan(nan) && !__builtin_isnan(inf));
    CHECK(__builtin_isinf(inf) && __builtin_isinf(-inf));
    CHECK(!__builtin_isinf(nan) && !__builtin_isinf(x));
    CHECK(__builtin_isfinite(x) && !__builtin_isfinite(inf));
    CHECK(__builtin_isnormal(x) && !__builtin_isnormal(z));
    CHECK(__builtin_iszero(-z) && !__builtin_issubnormal(x));
    CHECK(__builtin_isinf_sign(inf) == 1 && __builtin_isinf_sign(-inf) == -1);
    CHECK(__builtin_isinf_sign(x) == 0);
    CHECK(__builtin_fpclassify(1, 2, 3, 4, 5, nan) == 1);
    CHECK(__builtin_fpclassify(1, 2, 3, 4, 5, inf) == 2);
    CHECK(__builtin_fpclassify(1, 2, 3, 4, 5, x) == 3);
    CHECK(__builtin_fpclassify(1, 2, 3, 4, 5, z) == 5);
    CHECK(__builtin_isfpclass(x, 8) && !__builtin_isfpclass(x, 0x100));
    CHECK(__builtin_isless(x, z) && !__builtin_isgreater(x, z));
    CHECK(!__builtin_islessequal(nan, z) && __builtin_isunordered(x, nan));
    CHECK(__builtin_islessgreater(x, z) && __builtin_isgreaterequal(x, x));
    CHECK(__builtin_powil(x, 3) == -15.625L);
    CHECK(__builtin_powi(-2.0, 3) == -8);
}

/* what a double does not hold */
void precision()
{
#if __LDBL_MANT_DIG__ > 53
    long double one = 1, small = 0x1p-60L;
    CHECK(one + small != one);
    CHECK((double)(one + small) == 1.0);
    CHECK(0.1L != (long double)0.1);
    long double huge = 1e4000L;
    CHECK(huge > 1e308 && huge / 1e2000L > 1e308);
    unsigned long long all = ~0ull;
    CHECK((long double)all == 18446744073709551615.0L);
    CHECK((unsigned long long)(long double)all == all);
#endif
}

int main()
{
    operators();
    comparisons();
    conversions();
    objects();
    builtins();
    precision();
    printf("%d %d\n", failed, (int)(sizeof(S) == sizeof(long double)));
    return failed != 0;
}
