// A product of complex values is made in place; the helper is asked only when both parts of it are
// NaN, and then an infinite operand gives an infinite product (C Annex G.5.1).
#include <stdio.h>

template<typename C>
__attribute__((noinline)) C product(C x, C y)
{
    return x * y;
}
template<typename C>
__attribute__((noinline)) C power(C x, int n)
{
    C made = x;
    while (--n > 0)
        made *= x;
    return made;
}

static const char *kind(double v)
{
    if (__builtin_isnan(v))
        return "nan";
    if (!__builtin_isinf(v))
        return "finite";
    if (v < 0)
        return "-inf";
    return "inf";
}
template<typename C, typename T>
C of(T real, T imag)
{
    C made;
    __real__ made = real;
    __imag__ made = imag;
    return made;
}
template<typename C, typename T>
void all(const char *name)
{
    const T inf = __builtin_inf(), nan = __builtin_nan("");
    const T parts[] = {0, 1, -2, inf, -inf, nan};
    int number = 0;
    for (T a : parts)
        for (T b : parts)
            for (T c : parts)
                for (T d : parts) {
                    C made = product<C>(of<C, T>(a, b), of<C, T>(c, d));
                    if (number++ % 37 == 0)
                        printf("%s %d %s %s\n", name, number,
                               kind(__real__ made), kind(__imag__ made));
                }
    C made = power<C>(of<C, T>(1, 2), 5);
    printf("%s %g %g\n", name, (double)__real__ made, (double)__imag__ made);
}

int main()
{
    all<_Complex float, float>("float");
    all<_Complex double, double>("double");
    all<_Complex long double, long double>("long double");
}
