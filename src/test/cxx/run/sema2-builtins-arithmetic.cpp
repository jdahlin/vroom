/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [impl.clang] __builtin_popcountg, __builtin_mul_overflow of mixed
   widths and signedness (the product in infinite precision), labs, llabs,
   fabs and fabsf.  The exit status is the number of wrong values */
static_assert(__builtin_popcountg(0xf0f0u) == 8);
static_assert(__builtin_popcountg(~0ull) == 64);
static_assert(noexcept(__builtin_labs(1L)));
int wrong;
template <class A, class B, class R>
void product(A a, B b, R expected, bool overflows)
{
    R stored = 1;
    bool over = __builtin_mul_overflow(a, b, &stored);
    wrong += over != overflows;
    wrong += stored != expected;
}
template <class T> int ones(T x)
{
    return __builtin_popcountg(x);
}
int main()
{
    int array[1];
    wrong += __builtin_mul_overflow(2, 3, array) || array[0] != 6;
    volatile int minus = -1;
    volatile unsigned big = 0x80000000u;
    int m = minus;
    unsigned u = big;
    product(6, 7, 42, false);
    product(m, 1u, 0xffffffffu, true);
    product(m, m, 1u, false);
    product(u, 2, 0u, true);
    product(u, m, static_cast<int>(u), false);
    product(u, 1, static_cast<int>(u), true);
    product(100, 3, static_cast<signed char>(44), true);
    product(m, 100u, static_cast<signed char>(-100), false);
    long long low = static_cast<long long>(1ull << 63);
    product(low, static_cast<long long>(m), low, true);
    product(low, m, 1ull << 63, false);
    product(~0ull, 2u, ~0ull - 1, true);
    product(1ull << 32, 1ull << 32, 0ull, true);
    product(true, m, static_cast<short>(-1), false);
    wrong += ones(u) != 1;
    wrong += ones(static_cast<unsigned char>(m)) != 8;
    wrong += ones(static_cast<unsigned short>(m)) != 16;
    wrong += ones(~0ull) != 64;
    wrong += __builtin_labs(static_cast<long>(m) * 5) != 5;
    wrong += __builtin_llabs(static_cast<long long>(m) * 7) != 7;
    volatile double negative = -2.5;
    volatile float zero = -0.0f;
    wrong += __builtin_fabs(negative) != 2.5;
    wrong += __builtin_fabs(m) != 1.0;
    wrong += 1.0f / __builtin_fabsf(zero) < 0.0f;
    return wrong;
}
