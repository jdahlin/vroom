/* cxx-run-vflags: -fvir-cxx=only */
// the direct VIR builder's operators and conversions of __int128, long
// double (binary128 or x87) and _Float16
/* cxx-run-vflags: -fvir-cxx=only */
extern "C" int printf(const char *, ...);

typedef __int128 i128;
typedef unsigned __int128 u128;

static void words(u128 v)
{
    printf("%016llx%016llx\n", static_cast<unsigned long long>(v >> 64),
           static_cast<unsigned long long>(v));
}

static void show(long double v)
{
    // (x87 holds 10 bytes of the 16)
#ifdef __x86_64__
    printf("%016llx %04x\n", static_cast<unsigned long long>(
               __builtin_bit_cast(u128, v)),
           static_cast<unsigned>(__builtin_bit_cast(u128, v) >> 64) & 0xffff);
#else
    words(__builtin_bit_cast(u128, v));
#endif
}

__attribute__((noinline)) void integers(i128 a, i128 b, int n)
{
    u128 ua = a, ub = b;
    words(a + b);
    words(a - b);
    // (the products that overflow are unsigned; the signed one fits)
    words(ua * ub);
    words(a / b * b);
    words(a / b);
    words(a % b);
    words(ua / ub);
    words(ua % ub);
    words(a & b);
    words(a | b);
    words(a ^ b);
    words(-a);
    words(~a);
    words(+a);
    words(a << n);
    words(a >> n);
    words(ua >> n);
    words(a << static_cast<i128>(n));
    printf("%d %d\n", n << static_cast<i128>(2), !a);
    printf("%d%d%d%d%d%d\n", a == b, a != b, a < b, a <= b, a > b, a >= b);
    printf("%d%d%d%d\n", ua < ub, ua <= ub, ua > ub, ua >= ub);
    printf("%d%d%d\n", a < a, a <= a, a == a);
    printf("%d %u %lld %llu %d\n", static_cast<int>(a),
           static_cast<unsigned>(a), static_cast<long long>(a),
           static_cast<unsigned long long>(a), static_cast<bool>(a));
    printf("%a %a %a %a\n", static_cast<double>(a), static_cast<double>(ua),
           static_cast<double>(static_cast<float>(a)),
           static_cast<double>(static_cast<float>(ua)));
    i128 c = a;
    c += b;
    c -= 3;
    c *= ub;
    c /= 7;
    c %= b;
    c <<= n;
    c >>= 2;
    c |= 5;
    c &= a;
    c ^= b;
    words(c);
    words(c++);
    words(++c);
    words(c--);
    words(--c);
    c++;
    words(c);
    int small = 100;
    small += a;
    printf("%d\n", small);
}

__attribute__((noinline)) void from_scalars(int i, unsigned u, long long l,
                                            unsigned long long ul, float f,
                                            double d, signed char sc)
{
    words(static_cast<i128>(i));
    words(static_cast<i128>(u));
    words(static_cast<i128>(l));
    words(static_cast<u128>(ul));
    words(static_cast<u128>(i));
    words(static_cast<i128>(sc));
    words(static_cast<i128>(f));
    words(static_cast<u128>(d));
}

__attribute__((noinline)) void doubles(long double a, long double b)
{
    long double r[] = {a + b, a - b, a * b, a / b, -a, +a};
    for (long double v : r)
        show(v);
    printf("%d%d%d%d%d%d%d\n", a == b, a != b, a < b, a <= b, a > b, a >= b,
           !a);
    printf("%d %u %lld %d %d %a %a\n", static_cast<int>(a / 1e10L),
           static_cast<unsigned>(b), static_cast<long long>(a),
           static_cast<short>(b), static_cast<bool>(a),
           static_cast<double>(a),
           static_cast<double>(static_cast<float>(a)));
    words(static_cast<i128>(a));
    words(static_cast<u128>(b));
    long double c = a;
    c += b;
    c -= 1;
    c *= 3.5L;
    c /= b;
    show(c);
    show(c++);
    show(++c);
    show(c--);
    show(--c);
    c += 2.5;
    show(c);
    show(0.1L);
}

__attribute__((noinline)) void to_long_double(int i, unsigned u, long long l,
                                              float f, double d, i128 w,
                                              u128 uw)
{
    long double r[] = {static_cast<long double>(i),
                       static_cast<long double>(u),
                       static_cast<long double>(l),
                       static_cast<long double>(f),
                       static_cast<long double>(d),
                       static_cast<long double>(w),
                       static_cast<long double>(uw)};
    for (long double v : r)
        show(v);
}

template <class H>
__attribute__((noinline)) void halves(H a, H b, float f, double d, int i)
{
    H r[] = {static_cast<H>(a + b), static_cast<H>(a - b),
             static_cast<H>(a * b), static_cast<H>(a / b),
             static_cast<H>(-a),    static_cast<H>(f),
             static_cast<H>(d),     static_cast<H>(static_cast<short>(i))};
    for (H v : r)
        printf("%a\n", static_cast<double>(static_cast<float>(v)));
    printf("%d%d%d%d%d%d%d\n", a == b, a != b, a < b, a <= b, a > b, a >= b,
           !a);
    printf("%d %u %d %a\n", static_cast<int>(a), static_cast<unsigned>(b),
           static_cast<bool>(a), static_cast<double>(a));
    H c = a;
    c += b;
    c *= static_cast<H>(1.5f);
    c += f;
    c++;
    printf("%a\n", static_cast<double>(c));
}

constexpr i128 big = static_cast<i128>(1) << 100;
constexpr u128 top = static_cast<u128>(1) << 127;
constexpr long double third = 0.375L;
constexpr unsigned long long all = ~0ull;

__attribute__((noinline)) void constants()
{
    i128 x = big;
    u128 y = top;
    long double z = third;
    u128 w = all;
    u128 braced{7};
    i128 none{};
    words(x);
    words(y);
    words(w);
    words(braced);
    words(none);
    show(z);
    show(1.18973149535723176502e+4932L);
}

// -fwrapv: the comparison of a sum that overflows is not folded
__attribute__((noinline)) int greater_after_one(int x)
{
    int next = x + 1;
    next -= 0;
    return x + 1 > x || next > x;
}

int main()
{
    volatile int largest = 0x7fffffff;
    printf("%d\n", greater_after_one(largest));
    volatile long long seed = 0x123456789abcdef;
    i128 a = static_cast<i128>(seed) * seed * -3;
    integers(a, 1000003, 5);
    integers(1000003, a, 70);
    integers(-a, -17, 127);
    from_scalars(-5, 4000000000u, -(seed), 0xfedcba9876543210ull, -1.5e30f,
                 3.25e35, -7);
    doubles(static_cast<long double>(seed) / 1000, 3.25L);
    doubles(30000.75L, static_cast<long double>(30000.75L));
    to_long_double(-5, 4000000000u, -(seed), 1.5f, 0.1, a, -a);
    halves<_Float16>(3.25f16, 0.1f16, 1.0f / 3, 65519.999999, 1234);
    constants();
}
