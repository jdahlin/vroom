// [ext:gnu_library_builtins] the long double forms of libm's rounding,
// root, fused, min/max and scaling functions are calls of the C library's
// function of that name: the run time here has no libm, so the program
// defines them (simple bodies) and checks that the arguments reach them
// and their results come back.
extern "C" {
long double floorl(long double x)
{
    long long i = static_cast<long long>(x);
    if (static_cast<long double>(i) > x)
        i--;
    return static_cast<long double>(i);
}
long double sqrtl(long double x)
{
    long double r = x;
    for (int i = 0; i < 60; i++)
        r = (r + x / r) / 2;
    return r;
}
long double fmal(long double a, long double b, long double c)
{
    return a * b + c;
}
long double fminl(long double a, long double b)
{
    if (a < b)
        return a;
    return b;
}
long double fmaxl(long double a, long double b)
{
    if (a > b)
        return a;
    return b;
}
long double fdiml(long double a, long double b)
{
    if (a > b)
        return a - b;
    return 0;
}
long double scalbnl(long double x, int n)
{
    while (n-- > 0)
        x *= 2;
    return x;
}
}

int main()
{
    volatile long double x = 2.5L, y = 16.0L;
    if (__builtin_floorl(x) != 2.0L)
        return 1;
    if (__builtin_sqrtl(y) != 4.0L)
        return 2;
    if (__builtin_fmal(x, x, y) != 22.25L)
        return 3;
    if (__builtin_fminl(x, y) != 2.5L || __builtin_fmaxl(x, y) != 16.0L)
        return 4;
    if (__builtin_fdiml(y, x) != 13.5L || __builtin_fdiml(x, y) != 0.0L)
        return 5;
    if (__builtin_scalbnl(x, 3) != 20.0L)
        return 6;
    return 0;
}
