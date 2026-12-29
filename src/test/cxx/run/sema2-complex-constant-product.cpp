/* [ext:gnu_complex] C's annex G: a constant product or quotient with infinite,
   not-a-number or very large parts, as the run-time functions make it */
/* cxx-run-flags: -std=c++20 -Wno-c99-extensions */
using C = _Complex double;
constexpr double inf = __builtin_inf(), nan = __builtin_nan("");
constexpr double re(C c) { return __real__ c; }
constexpr double im(C c) { return __imag__ c; }
constexpr C product = C{inf, nan} * C{1, 1};
constexpr C large = C{1e300, 0} * C{1e300, 1};
constexpr C quotient = C{1, 1} / C{inf, inf};
constexpr C by_zero = C{1, 1} / C{0, 0};
constexpr C scaled = C{1e300, 1e300} / C{1e300, 1e300};
static_assert(__builtin_isinf(re(product)) && __builtin_isinf(im(product)));
static_assert(re(large) == inf && im(large) == 1e300);
static_assert(re(quotient) == 0 && im(quotient) == 0);
static_assert(re(by_zero) == inf && im(by_zero) == inf);
static_assert(re(scaled) == 1 && im(scaled) == 0);
int main()
{
    volatile double one = 1, big = 1e300, infinite = inf;
    C a = C{big, big} / C{big, big};
    C b = C{one, one} / C{infinite, infinite};
    /* (a run-time function may round otherwise: Apple's does) */
    if (__builtin_fabs(re(a) - re(scaled)) > 1e-15 ||
        __builtin_fabs(im(a) - im(scaled)) > 1e-15 || re(b) != 0 || im(b) != 0)
        return 1;
    return 0;
}
