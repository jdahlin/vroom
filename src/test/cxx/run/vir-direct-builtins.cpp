//% flags -fvir-cxx=only
// [ext:clang_builtin_functions] builtins of values known only at run time:
// overflow, bit, classification, atomic and hint builtins.
extern "C" int printf(const char *, ...);

template <class A, class B, class R> void checked(A a, B b, R r)
{
    bool add = __builtin_add_overflow(a, b, &r);
    printf("%d %lld ", add, static_cast<long long>(r));
    bool sub = __builtin_sub_overflow(a, b, &r);
    printf("%d %lld ", sub, static_cast<long long>(r));
    bool mul = __builtin_mul_overflow(a, b, &r);
    printf("%d %lld\n", mul, static_cast<long long>(r));
}

template <class T> void stdc(T v)
{
    printf("%d %d %d %d %d %d %d %d %d %d %d %d %llu\n",
           (int)__builtin_stdc_leading_zeros(v),
           (int)__builtin_stdc_leading_ones(v),
           (int)__builtin_stdc_trailing_zeros(v),
           (int)__builtin_stdc_trailing_ones(v),
           (int)__builtin_stdc_first_leading_one(v),
           (int)__builtin_stdc_first_leading_zero(v),
           (int)__builtin_stdc_first_trailing_one(v),
           (int)__builtin_stdc_first_trailing_zero(v),
           (int)__builtin_stdc_count_ones(v),
           (int)__builtin_stdc_count_zeros(v),
           (int)__builtin_stdc_bit_width(v),
           (int)__builtin_stdc_has_single_bit(v),
           (unsigned long long)__builtin_stdc_bit_floor(v));
}

/* __builtin_clrsbl, as of an 8-byte long on every target */
static int redundant_signs_of_long(long long v)
{
    long l = (long)v;
    if (l != v)
        return __builtin_clrsbll(v);
    return __builtin_clrsbl(l) + (int)(64 - 8 * sizeof(long));
}

void bits(unsigned long long v)
{
    unsigned char c = static_cast<unsigned char>(v);
    unsigned short s = static_cast<unsigned short>(v);
    unsigned u = static_cast<unsigned>(v);
    stdc(c);
    stdc(s);
    stdc(u);
    stdc(v);
    printf("%d %d %d\n", __builtin_clrsb((int)v),
           redundant_signs_of_long((long long)v),
           __builtin_clrsbll((long long)v));
    printf("%x %x %x %llx %x\n", __builtin_bitreverse8(c),
           __builtin_bitreverse16(s), __builtin_bitreverse32(u),
           (unsigned long long)__builtin_bitreverse64(v),
           __builtin_bswap16(s));
    printf("%x %x %llx\n", __builtin_bswapg(s), __builtin_bswapg(u),
           (unsigned long long)__builtin_bswapg(v));
    printf("%x %x %x %x\n", __builtin_rotateleft8(c, u),
           __builtin_rotateleft16(s, 19), __builtin_rotateright8(c, 3),
           __builtin_rotateright16(s, u));
    printf("%d %d\n", __builtin_clzg(s, -1), __builtin_ctzg(u, 99));
}

void classified(double d, float f)
{
    printf("%d %d %d %d %d %d\n", !!__builtin_isinf(d),
           __builtin_isfinite(d), __builtin_iszero(d), !!__builtin_isinf(f),
           __builtin_isfinite(f), __builtin_iszero(f));
}

_Atomic(double) shared_double;
_Atomic(int) shared_int;

void atomics(double v, int i, _Atomic(double) *dp, _Atomic(int) *ap)
{
    __c11_atomic_init(dp, v);
    __c11_atomic_store(dp, v + 1, 5);
    double old = __c11_atomic_exchange(dp, v + 2, 5);
    printf("%g %g\n", old, __c11_atomic_load(dp, 5));
    __c11_atomic_init(ap, i);
    int expected = i + 1;
    bool first = __c11_atomic_compare_exchange_strong(ap, &expected, 7, 5, 5);
    printf("%d %d ", first, expected);
    bool second = __c11_atomic_compare_exchange_strong(ap, &expected, 7, 5, 5);
    printf("%d %d %d\n", second, expected, __c11_atomic_load(ap, 5));
    long x = i, e = i;
    bool third = __atomic_compare_exchange_n(&x, &e, 9L, false, 5, 5);
    __c11_atomic_signal_fence(5);
    printf("%d %ld %ld\n", third, e, x);
}

int hints(int *p, int n)
{
    int count = n;
    __builtin_prefetch(p + count++);
    __builtin_assume_dereferenceable(p, sizeof(int));
    __builtin_assume_separate_storage(p, &count);
    return count + __builtin_constant_p(n) + __builtin_is_constant_evaluated();
}

int main()
{
    volatile long long values[] = {0,
                                   1,
                                   -1,
                                   2,
                                   100,
                                   -128,
                                   46341,
                                   2147483647,
                                   -2147483647 - 1,
                                   4294967295LL,
                                   9223372036854775807LL,
                                   -9223372036854775807LL - 1};
    for (long long a : values)
        for (long long b : values) {
            int i = (int)a, j = (int)b;
            unsigned u = (unsigned)a, w = (unsigned)b;
            checked(i, j, 0);
            checked(u, w, 0u);
            checked(u, w, 0);
            checked(i, j, 0u);
            checked(i, w, 0LL);
            checked(u, w, 0ULL);
            checked(u, w, 0LL);
            checked((signed char)a, (unsigned char)b, (short)0);
            checked(a, b, 0LL);
            checked((unsigned long long)a, (unsigned long long)b, 0ULL);
            checked(a, j, 0);
            unsigned out;
            unsigned sum = __builtin_addc(u, w, (unsigned)(b & 1), &out);
            printf("%u %u\n", sum, out);
        }
    for (long long a : values)
        bits(a);
    volatile double inf = __builtin_inff();
    volatile double zero = 0.0;
    double nan = zero / zero;
    classified(inf, -__builtin_huge_valf());
    classified(-inf, 0.0f);
    classified(nan, 1.0f);
    classified(-0.0, (float)nan);
    atomics(values[4], values[3], &shared_double, &shared_int);
    int x = 0;
    printf("%d\n", hints(&x, (int)values[0]));
}
