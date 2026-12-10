/* [ext:gnu_complex] + - * / of two operands of one complex type (libc++'s
   complex<T>::operator* and / on __builtin()), * and / through Annex G's
   __mul?c3 and __div?c3 as clang does; libc++'s __make_complex through
   __builtin_complex */
template <class T> struct BuiltinOf;
template <> struct BuiltinOf<float> { typedef _Complex float Type; };
template <> struct BuiltinOf<double> { typedef _Complex double Type; };
template <class T> struct Complex {
    T re, im;
    typedef typename BuiltinOf<T>::Type Builtin;
    Complex(T r, T i) : re(r), im(i) {}
    explicit Complex(Builtin v) : re(__real__ v), im(__imag__ v) {}
    Builtin builtin() const { return __builtin_complex(re, im); }
};
template <class T> Complex<T> operator*(const Complex<T> &a, const Complex<T> &b)
{
    return Complex<T>(a.builtin() * b.builtin());
}
template <class T> Complex<T> operator/(const Complex<T> &a, const Complex<T> &b)
{
    return Complex<T>(a.builtin() / b.builtin());
}
template <class T> Complex<T> operator+(const Complex<T> &a, const Complex<T> &b)
{
    return Complex<T>(a.builtin() + b.builtin());
}
#include <stdio.h>
__attribute__((noinline)) _Complex double mul(_Complex double a, _Complex double b) { return a * b; }
__attribute__((noinline)) _Complex double div(_Complex double a, _Complex double b) { return a / b; }
__attribute__((noinline)) _Complex float mulf(_Complex float a, _Complex float b) { return a * b; }
__attribute__((noinline)) _Complex float divf(_Complex float a, _Complex float b) { return a / b; }
__attribute__((noinline)) _Complex double addsub(_Complex double a, _Complex double b) { return a + b - b - b; }
int main()
{
    _Complex double a = __builtin_complex(1.0, 2.0), b = __builtin_complex(3.0, 4.0);
    _Complex double p = mul(a, b), q = div(p, b), s = addsub(a, b);
    printf("%g %g %g %g %g %g\n", __real__ p, __imag__ p, __real__ q, __imag__ q, __real__ s, __imag__ s);
    _Complex float af = __builtin_complex(1.5f, -2.0f), bf = __builtin_complex(0.5f, 4.0f);
    _Complex float pf = mulf(af, bf), qf = divf(pf, bf);
    printf("%g %g %g %g\n", __real__ pf, __imag__ pf, __real__ qf, __imag__ qf);
    double inf = __builtin_inf();
    _Complex double i = mul(__builtin_complex(inf, inf), __builtin_complex(1.0, 0.0));
    printf("%g %g\n", __real__ i, __imag__ i);
    Complex<double> x(1, 2), y(3, -1);
    Complex<double> z = x * y / (x + y);
    printf("%.17g %.17g\n", z.re, z.im);
    return 0;
}
