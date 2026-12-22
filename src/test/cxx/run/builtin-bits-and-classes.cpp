/* [impl.clang] the builtins that count, swap and rotate bits, check
   overflow, classify floating-point values and align, of run-time operands */
extern "C" int printf(const char *, ...);
/* (unsigned long has 32 bits on Windows) */
using Word = __UINTPTR_TYPE__;

/* (long has 32 bits on Windows: what is printed of one counts from its top) */
constexpr int long_bits = sizeof(long) * 8;

template <class T> T hidden(T value)
{
    volatile T held = value;
    return held;
}

void counts(unsigned x, unsigned long long y, unsigned long long z)
{
    printf("%d %d %d %d %d %d\n", __builtin_clz(x), __builtin_ctz(x),
           __builtin_clzl((unsigned long)y | 1ul << (long_bits - 2)),
           __builtin_ctzl((unsigned long)y), __builtin_clzll(z),
           __builtin_ctzll(z));
    printf("%d %d %d %d\n", __builtin_popcount(x), __builtin_popcountll(z),
           __builtin_parity(x), __builtin_parityll(z));
    printf("%x %llx %x\n", __builtin_bswap32(x), (unsigned long long)__builtin_bswap64(y),
           __builtin_bswap16((unsigned short)x));
    printf("%x %x %x %llx\n", __builtin_bitreverse8((unsigned char)x),
           __builtin_bitreverse16((unsigned short)x), __builtin_bitreverse32(x),
           (unsigned long long)__builtin_bitreverse64(y));
    printf("%x %x %x %llx\n", __builtin_rotateleft8((unsigned char)x, 3),
           __builtin_rotateright16((unsigned short)x, 5),
           __builtin_rotateleft32(x, x), (unsigned long long)__builtin_rotateright64(y, 65));
}

void zeros(int x, long long y)
{
    printf("%d %d %d %d\n", __builtin_ffs(x), __builtin_ffsll(y),
           __builtin_clrsb(x), __builtin_clrsbll(y));
}

template <class T> void generic(T x)
{
    printf("%d %d %d %d %d\n", __builtin_clzg(x, -1), __builtin_ctzg(x, 99),
           __builtin_popcountg(x), (int)sizeof(__builtin_bswapg(x)),
           (int)(__builtin_bswapg(x) & 0xff));
}

template <class T> void standard(T x)
{
    printf("%u %u %u %u %u %u %u %u %u %u %u %d", __builtin_stdc_leading_zeros(x),
           __builtin_stdc_leading_ones(x), __builtin_stdc_trailing_zeros(x),
           __builtin_stdc_trailing_ones(x), __builtin_stdc_first_leading_zero(x),
           __builtin_stdc_first_leading_one(x),
           __builtin_stdc_first_trailing_zero(x),
           __builtin_stdc_first_trailing_one(x), __builtin_stdc_count_ones(x),
           __builtin_stdc_count_zeros(x), __builtin_stdc_bit_width(x),
           (int)__builtin_stdc_has_single_bit(x));
    printf(" %llu", (unsigned long long)__builtin_stdc_bit_floor(x));
    if (x <= 1 << (sizeof(T) * 8 - 2) / 2)
        printf(" %llu", (unsigned long long)__builtin_stdc_bit_ceil(x));
    printf("\n");
}

template <class A, class B, class R> void overflow(A a, B b)
{
    R sum, difference, product;
    bool s = __builtin_add_overflow(a, b, &sum);
    bool d = __builtin_sub_overflow(a, b, &difference);
    bool p = __builtin_mul_overflow(a, b, &product);
    printf("%d %lld %d %lld %d %lld\n", s, (long long)sum, d,
           (long long)difference, p, (long long)product);
}

void typed(int a, long b, unsigned c, unsigned long long d)
{
    int i;
    long l;
    unsigned u;
    unsigned long long w;
    printf("%d", __builtin_sadd_overflow(a, 1, &i));
    printf(" %d %d", i, __builtin_smull_overflow(b, 3, &l));
    printf(" %d %d", l == -b, __builtin_usub_overflow(c, 7, &u));
    printf(" %u %d", u, __builtin_uaddll_overflow(d, d, &w));
    printf(" %llu\n", w);
    unsigned carried;
    unsigned char small;
    printf("%u", __builtin_addc(c, ~0u, 1u, &carried));
    printf(" %u %u", carried, __builtin_subc(c, 5u, 1u, &carried));
    printf(" %u %d", carried, __builtin_addcb(200, 55, 1, &small));
    printf(" %d %d", small, __builtin_subcb(3, 3, 1, &small));
    printf(" %d\n", small);
}

template <class T> void classes(T x)
{
    printf("%d%d%d%d%d%d%d %d %d %d %d\n", __builtin_isnan(x) != 0,
           __builtin_isinf(x) != 0, __builtin_isfinite(x) != 0,
           __builtin_isnormal(x) != 0, __builtin_issubnormal(x) != 0,
           __builtin_iszero(x) != 0, __builtin_signbit(x) != 0,
           __builtin_isinf_sign(x), __builtin_issignaling(x) != 0,
           __builtin_fpclassify(10, 20, 30, 40, 50, x),
           __builtin_isfpclass(x, 0x2 | 0x4 | 0x100) != 0);
}

void compared(double x, float y)
{
    printf("%d%d%d%d%d%d\n", __builtin_isgreater(x, y),
           __builtin_isgreaterequal(x, y), __builtin_isless(x, y),
           __builtin_islessequal(x, y), __builtin_islessgreater(x, y),
           __builtin_isunordered(x, y));
}

void aligned(int x, char *p)
{
    printf("%d %d %d", __builtin_align_up(x, 16), __builtin_align_down(x, 16),
           (int)__builtin_is_aligned(x, 4));
    char *up = __builtin_align_up(p, 64);
    printf(" %d %d\n", (int)__builtin_is_aligned(up, 64),
           (int)(up - __builtin_align_down(p + 63, 64)));
}

int main()
{
    counts(hidden(0x00f0a120u), hidden(0x0000120034005600ull),
           hidden(0x8000000000000001ull));
    zeros(hidden(0), hidden(0x100000000ll));
    zeros(hidden(-1), hidden(-256ll));
    zeros(hidden(0x7fff0000), hidden(0ll));
    generic<unsigned char>(hidden((unsigned char)0));
    generic<unsigned char>(hidden((unsigned char)0x30));
    generic<unsigned short>(hidden((unsigned short)0x1230));
    generic<unsigned>(hidden(0u));
    generic<unsigned long long>(hidden(1ull << 40));
    standard<unsigned char>(hidden((unsigned char)0));
    standard<unsigned char>(hidden((unsigned char)0xff));
    standard<unsigned short>(hidden((unsigned short)0x0f10));
    standard<unsigned>(hidden(5u));
    standard<Word>(hidden(~Word(0)));
    overflow<int, int, int>(hidden(2147483647), hidden(1));
    overflow<int, unsigned, unsigned char>(hidden(-1), hidden(255u));
    overflow<long, unsigned long, long>(hidden(-5l), hidden(9ul));
    overflow<unsigned long long, unsigned long long, unsigned long long>(
        hidden(~0ull), hidden(2ull));
    overflow<long long, long long, long long>(hidden(1ll << 62),
                                              hidden(-(1ll << 62)));
    typed(hidden(2147483647), hidden(1l << (long_bits - 2)), hidden(3u), hidden(1ull << 63));
    double infinity = __builtin_inf();
    classes(hidden(__builtin_nan("")));
    classes(hidden(infinity));
    classes(hidden(-infinity));
    classes(hidden(1.5));
    classes(hidden(-0.0));
    classes(hidden(4e-320));
    classes(hidden(__builtin_nanf("0x12")));
    classes(hidden(-__builtin_huge_valf()));
    classes(hidden(1e-40f));
    compared(hidden(1.0), hidden(2.0f));
    compared(hidden(2.0), hidden(2.0f));
    compared(hidden(__builtin_nan("1")), hidden(2.0f));
    char buffer[128];
    aligned(hidden(37), buffer);
    if (__builtin_expect(hidden(1), 1))
        printf("%d\n", __builtin_classify_type(1.5));
    return (int)__builtin_expect_with_probability(hidden(0), 1, 0.5);
}
