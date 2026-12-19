/* cxx-run-flags: -std=gnu++17 */
/* [ext:gnu_complex]: the floating conversion of each part to _Complex long double, from _Complex double and _Complex float, back, and from a real (libstdc++'s complex<long double>(const complex<double>&)) */
_Complex long double widen(_Complex double z) { return z; }
_Complex long double widen_f(_Complex float z) { return z; }
_Complex long double make(long double x) { return x; }
_Complex double narrow(_Complex long double z) { return z; }
int main() {
    _Complex long double w = widen(__builtin_complex(1.5, 2.5));
    _Complex long double f = widen_f(__builtin_complex(3.0f, 4.0f));
    _Complex long double m = make(7.0L);
    _Complex double n = narrow(w);
    return __real__ w == 1.5L && __imag__ w == 2.5L && __real__ f == 3.0L && __imag__ f == 4.0L &&
           __real__ m == 7.0L && __imag__ m == 0.0L && __real__ n == 1.5 && __imag__ n == 2.5 ? 0 : 1;
}
