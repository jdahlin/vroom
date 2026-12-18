/* [expr.const], [basic.fundamental]/12: long double arithmetic whose values no
   double holds (x87's 64-bit significand): operators, comparisons,
   conversions both ways, objects, and the builtins <cmath> folds (fabsl,
   copysignl, fmin, fmax).  Every assertion is also accepted by clang. */
extern "C" int printf(const char *, ...);

/* (the values are x87's: binary128 and a double give others) */
#if __LDBL_MANT_DIG__ == 64
#define third (1.0L / 3)
static_assert(third * 3 == 1.0L);
static_assert(third + third + third == 1.0L);
static_assert(third < 0.34L && third > 0.33L);
static_assert(0.1L + 0.2L == 0.3L);
static_assert(!(0.1L + 0.2L > 0.3L));
static_assert(1.0L + 1e-18L > 1.0L);
static_assert(1.0L + 1e-20L == 1.0L);
static_assert(-third < 0 && -(-third) == third);

constexpr long double series(int n)
{
    long double sum = 0;
    long double term = 1;
    for (int i = 0; i < n; i++) {
        sum += term;
        term /= 2;
    }
    return sum;
}
static_assert(series(70) == 2.0L - 1.0L / 0x1p69L);
static_assert(series(80) == 2.0L - 1.0L / 0x1p79L || series(80) == 2.0L);

/* conversions */
static_assert((double)third == 1.0 / 3);
static_assert((float)third == 1.0f / 3);
static_assert((long long)9223372036854775807.0L == 9223372036854775807LL);
static_assert((long long)(9007199254740993.0L) == 9007199254740993LL);
static_assert((long double)9007199254740993LL != 9007199254740992.0L);
static_assert((long double)18446744073709551615ULL != 18446744073709551616.0L);
static_assert((unsigned __int128)1e30L > (unsigned __int128)1e29L);
static_assert((bool)third && !(bool)0.0L);
static_assert((int)-2.9L == -2);

/* objects, functions, variables */
struct Point {
    long double x, y;
};
constexpr Point scaled(Point p, long double k) { return {p.x * k, p.y * k}; }
constexpr bool scaled_point()
{
    Point p = scaled({third, 2 * third}, 3);
    return p.x == 1.0L && p.y == 2.0L && p.x + p.y == 3.0L;
}
static_assert(scaled_point());

constexpr bool array_sum()
{
    long double table[3] = {third, third * 2, third * 3};
    return table[0] + table[1] == table[2];
}
static_assert(array_sum());

/* the builtins <cmath> folds (of values a double holds) */
static_assert(__builtin_fabsl(-2.5L) == 2.5L);
static_assert(__builtin_copysignl(2.0L, -1.0L) == -2.0L);
static_assert(__builtin_fminl(1.0L, 2.0L) == 1.0L);
static_assert(__builtin_fmaxl(1.0L, 2.0L) == 2.0L);
static_assert(__builtin_fmin(1.0, 2.0) == 1.0 && __builtin_fmax(1.0, 2.0) == 2.0);
static_assert(__builtin_fminf(1.0f, __builtin_nanf("")) == 1.0f);
static_assert(__builtin_fmax(__builtin_nan(""), 3.0) == 3.0);
static_assert(__builtin_signbit(__builtin_fminimum_num(-0.0, 0.0)));
static_assert(!__builtin_signbit(__builtin_fmaximum_num(-0.0, 0.0)));

/* NaN and infinity */
static_assert(__builtin_nanl("") != __builtin_nanl(""));
static_assert(__builtin_huge_vall() * 2 == __builtin_huge_vall());
static_assert(1e4000L * 10 > 1e4000L);

#endif

/* a double-held long double converts to _Float16 as before; fmin and fmax
   return a signaling NaN quieted, the *_num pair take the other operand */
constexpr _Float16 half(long double x) { return (_Float16)x; }
static_assert(half(1.5L) == 1.5f);
constexpr unsigned long long bits(double d)
{
    return __builtin_bit_cast(unsigned long long, d);
}
static_assert(bits(__builtin_fmin(__builtin_nans("0x5"), 1.0)) ==
              0x7ff8000000000005ULL);
static_assert(__builtin_fminimum_num(__builtin_nans("0x5"), 1.0) == 1.0);

int main()
{
    printf("ok\n");
    return 0;
}
