//% flags -ffp-model=strict
//% requires arch=x86_64
// #1998: `<` and its like raise "invalid" for a quiet NaN, == and isless do not.
// #2017: x87's long double becomes an unsigned long in one conversion, which
// raises nothing where the value fits.
// (fenv.h's functions: the SSE and x87 status and control words)
enum { INVALID = 1, INEXACT = 0x20 };

static void exceptions_clear()
{
    unsigned control;

    __asm__ volatile("fnclex; stmxcsr %0" : "=m"(control));
    control &= ~0x3fu;
    __asm__ volatile("ldmxcsr %0" : : "m"(control));
}

static unsigned exceptions()
{
    unsigned control;
    unsigned short status;

    __asm__ volatile("fnstsw %1; stmxcsr %0" : "=m"(control), "=m"(status));
    return (control | status) & 0x3f;
}

static int failed;

static void check(bool value, bool invalid)
{
    if (value || ((exceptions() & INVALID) != 0) != invalid)
        failed++;
    exceptions_clear();
}

#ifndef _WIN32 // (long double is double there, and long has 32 bits)
static void converts(long double from, unsigned long to, bool inexact)
{
    volatile long double x = from;
    exceptions_clear();
    volatile unsigned long made = static_cast<unsigned long>(x);
    if (made != to || (exceptions() & INVALID) ||
        ((exceptions() & INEXACT) != 0) != inexact)
        failed++;
    exceptions_clear();
}
#endif

int main()
{
    volatile double nan = __builtin_nan(""), one = 1.0;
    exceptions_clear();
    check(nan < one, true);
    check(nan <= one, true);
    check(one > nan, true);
    check(one >= nan, true);
    check(nan == one, false);
    check(!(nan != one), false);
    check(__builtin_isless(nan, one), false);
    check(__builtin_islessgreater(nan, one), false);

#ifndef _WIN32
    converts(0.0L, 0, false);
    converts(3.5L, 3, true);
    converts(9223372036854775807.0L, 9223372036854775807UL, false);
    converts(9223372036854775808.0L, 9223372036854775808UL, false);
    converts(1e19L, 10000000000000000000UL, false);
    converts(18446744073709551615.0L, 18446744073709551615UL, false);
#endif
    return failed;
}
