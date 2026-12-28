/* [expr.const], [basic.fundamental]/12: constant expressions on long double
   values that no double holds, each compared with the same operations at run
   time (a namespace-scope `long double g = -0.1L` was initialized to -0.0) */
static volatile long double tenth = 0.1L, three = 3.0L, one = 1.0L;

struct Pair {
    int i;
    long double v;
};
template <int N> struct Inverse {
    static constexpr long double value = 1.0L / N;
    static inline const long double negative = -1.0L / N;
};

long double negated = -0.1L, twice_negated = -(-0.1L), plus = +0.1L;
long double chosen = 0.1L > 0 ? 0.1L : 0;
constexpr long double third = 1.0L / 3, minus_third = -third;
constexpr Pair pair{1, -0.1L};
const long double array[2] = {0.1L, -0.1L};
constinit long double sum = 0.1L + third;
double narrowed = 0.1L / 3;
constexpr long double beyond_double = 1e300L * 1e300L;

constexpr long double power(long double x, int n)
{
    long double r = 1;
    while (n-- > 0)
        r *= x;
    return r;
}
consteval long double immediate(long double x)
{
    return x / 3;
}

#if __LDBL_MANT_DIG__ > 53
static_assert(third != 1.0 / 3 && third * 3 == 1);
static_assert(-0.1L < 0 && 0.1L && !(0.1L == 0.1));
#endif
static_assert(minus_third == -third && __builtin_fabsl(minus_third) == third);
static_assert(__builtin_copysignl(0.1L, -1) == -0.1L);
static_assert((int)(-12.7L) == -12 && (int)(0.1L * 1000) == 100);
#if __LDBL_MANT_DIG__ > 53
static_assert((unsigned long long)18446744073709551615.0L == ~0ULL);
static_assert((long double)~0ULL == 18446744073709551615.0L);
#endif

int main()
{
    long double x = tenth, y = one / three;
    if (negated != -x || twice_negated != x || plus != x || chosen != x)
        return 1;
    if (third != y || minus_third != -y || Inverse<3>::value != y ||
        Inverse<3>::negative != -y)
        return 2;
    if (pair.v != -x || array[0] != x || array[1] != -x)
        return 3;
    if (sum != x + y || narrowed != (double)(x / three))
        return 4;
    long double runtime = 1;
    for (int i = 0; i < 30; i++)
        runtime *= x + one;
    constexpr long double folded = power(0.1L + 1, 30);
    if (folded != runtime || immediate(0.1L) != x / three)
        return 5;
    volatile long double large = 1e300L;
    if (beyond_double != large * large)
        return 6;
    constexpr long double local = -0.1L;
    auto closure = [] { return local; };
    if (closure() != -x)
        return 7;
    return 0;
}
