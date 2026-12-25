/* [ext:gnu_complex] _Complex long double: passed, returned (st(0) and st(1) on x86-64, q0 and q1 on arm64), its parts, the conjugate and the C library's c*l functions; the output is clang's.
   On Windows the calls are csqrtl and cabsl, as clang's: Wine's ucrtbase has neither (nor csqrt) */
/* cxx-run-requires: runner!=wine */
extern "C" int printf(const char *, ...);
typedef _Complex long double C;
__attribute__((noinline)) long double re(C z) { return __real__ z; }
__attribute__((noinline)) long double im(C z) { return __imag__ z; }
__attribute__((noinline)) C make(long double a, long double b) { return __builtin_complex(a, b); }
__attribute__((noinline)) C twice(C z) { return z; }
__attribute__((noinline)) C conj_of(C z) { return __builtin_conjl(z); }
__attribute__((noinline)) long double mag(C z) { return __builtin_cabsl(z); }
__attribute__((noinline)) C root(C z) { return __builtin_csqrtl(z); }
__attribute__((noinline)) C local(long double a)
{
    C z = make(a, 2 * a);
    C w = twice(z);
    return __builtin_conjl(w);
}
__attribute__((noinline)) long double parts(C z)
{
    return __builtin_creall(z) * 10 + __builtin_cimagl(z);
}
int main()
{
    C z = make(3.0L / 7, -4.0L / 3);
    C c = conj_of(twice(z));
    C q = local(1.5L);
    C r = root(make(3, 4));
    printf("%.15Lg %.15Lg\n", re(z), im(z));
    printf("%.15Lg %.15Lg\n", re(c), im(c));
    printf("%.15Lg %.15Lg\n", re(q), im(q));
    printf("%.15Lg %.15Lg %.15Lg\n", mag(make(3, 4)), re(r), im(r));
    printf("%.15Lg\n", parts(make(3, 4)));
    return 0;
}
