/* [expr.const], [basic.fundamental]/12: long double arithmetic whose values no
   double holds (x87's 64-bit significand): operators, comparisons,
   conversions both ways, variables, objects, bit_cast, and the builtins
   <cmath> folds (fabsl, copysignl, fminl, fmaxl, the classifications).  The
   values are what clang evaluates. */
extern "C" int printf(const char *, ...);

/* (the values are x87's: a target whose long double is another format, as
   arm64's binary128 or the Microsoft ABI's double, prints the same line) */
#if __LDBL_MANT_DIG__ == 64

constexpr long double third = 1.0L / 3;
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
constexpr Point p = scaled({third, 2 * third}, 3);
static_assert(p.x == 1.0L && p.y == 2.0L);
static_assert(p.x + p.y == 3.0L);

constexpr bool array_sum()
{
    long double table[3] = {third, third * 2, third * 3};
    return table[0] + table[1] == table[2];
}
static_assert(array_sum());

/* the object representation: x87's 10 bytes */
struct Bits {
    unsigned long long significand;
    unsigned short sign_exponent;
};
constexpr Bits bits = __builtin_bit_cast(Bits, third);
static_assert(bits.significand == 0xaaaaaaaaaaaaaaabULL);
static_assert(bits.sign_exponent == 0x3ffd);
static_assert(__builtin_bit_cast(long double, bits) == third);

/* the builtins <cmath> folds */
static_assert(__builtin_fabsl(-third) == third);
static_assert(__builtin_copysignl(third, -1.0L) == -third);
static_assert(__builtin_fminl(third, 0.25L) == 0.25L);
static_assert(__builtin_fmaxl(third, 0.25L) == third);
static_assert(__builtin_fmin(1.0, 2.0) == 1.0 && __builtin_fmax(1.0, 2.0) == 2.0);
static_assert(__builtin_fminf(1.0f, __builtin_nanf("")) == 1.0f);
static_assert(__builtin_fmax(__builtin_nan(""), 3.0) == 3.0);
static_assert(__builtin_isnormal(third) && !__builtin_issubnormal(third));
static_assert(__builtin_issubnormal(1e-4940L) && !__builtin_isnormal(1e-4940L));
static_assert(__builtin_isgreater(third, 0.25L) && __builtin_isless(0.25L, third));
static_assert(__builtin_signbit(-third) && !__builtin_signbit(third));
static_assert(__builtin_fpclassify(0, 1, 2, 3, 4, third) == 2);
static_assert(__builtin_isfpclass(third, 0x100));

/* NaN and infinity */
static_assert(__builtin_nanl("") != __builtin_nanl(""));
static_assert(__builtin_huge_vall() * 2 == __builtin_huge_vall());
static_assert(1e4000L * 10 > 1e4000L);

/* a negative value that truncates to the type's minimum fits it */
constexpr int truncated(long double x)
{
    return static_cast<int>(x);
}
static_assert(truncated(-2147483648.5L) == -2147483647 - 1);

/* a long double converts to _Float16 through the evaluator too */
constexpr _Float16 narrowed(long double x)
{
    return static_cast<_Float16>(x);
}
static_assert(narrowed(1.0L) == 1.0);

/* both operands NaN: the *_num builtins give a quiet one */
static_assert(!__builtin_issignaling(
    __builtin_fminimum_numl(__builtin_nanl(""), __builtin_nansl(""))));

int main()
{
    printf("%d %d\n", static_cast<int>(third * 3 == 1.0L),
           static_cast<int>(bits.significand >> 60));
    return 0;
}
#else
int main()
{
    printf("1 10\n");
    return 0;
}
#endif
