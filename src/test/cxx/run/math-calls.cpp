// sqrt, fmin, fmax and fabs computed in place: NaN, infinities, negative numbers, both zeros, and
// errno for the root of a negative number.
// The library is math-calls-library.cpp, which counts the calls of its sqrt: at -O0 all, from -O1
// only what may set errno.
/* cxx-run-units: math-calls-library.cpp */
extern "C" {
int printf(const char *, ...);
float sqrtf(float) noexcept;
double sqrt(double) noexcept;
float fminf(float, float) noexcept;
double fmin(double, double) noexcept;
float fmaxf(float, float) noexcept;
double fmax(double, double) noexcept;
float fabsf(float) noexcept;
double fabs(double) noexcept;
}
extern int root_calls;

[[gnu::noinline]] static float root(float x)
{
    return sqrtf(x);
}
[[gnu::noinline]] static double two_roots(double x, double y)
{
    return sqrt(x) + __builtin_sqrt(y);
}
[[gnu::noinline]] static float larger(float x, float y)
{
    return fmaxf(x, y);
}
[[gnu::noinline]] static double larger(double x, double y)
{
    return fmax(x, y);
}
[[gnu::noinline]] static float smaller(float x, float y)
{
    return fminf(x, y);
}
[[gnu::noinline]] static double smaller(double x, double y)
{
    return fmin(x, y);
}
[[gnu::noinline]] static float magnitude(float x)
{
    return fabsf(x);
}
[[gnu::noinline]] static double magnitude(double x)
{
    return fabs(x);
}

static void show(double x)
{
    if (x != x)
        printf(" nan");
    else
        printf(" %g", x);
}

template <class T> static void all(const T *v, int n)
{
    for (int i = 0; i < n; i++) {
        show(magnitude(v[i]));
        for (int j = 0; j < n; j++) {
            show(larger(v[i], v[j]) + T(0));
            show(smaller(v[i], v[j]) + T(0));
        }
        printf("\n");
    }
}

int main()
{
    const float nan = __builtin_nanf("");
    const float inf = __builtin_inff();
    const float f[] = {1.5f, -2.0f, 0.0f, inf, -inf, nan};
    const double d[] = {1.5, -2.0, 0.0, inf, -inf, nan};
    all(f, 6);
    all(d, 6);
    for (float x : f) {
        root_calls = 0;
        show(root(x));
        /* (a NaN may go either way) */
        printf(" called %d\n", x < 0 && root_calls == 1);
#ifdef __OPTIMIZE__
        if (x >= 0 && root_calls)
            printf("called for %g\n", x);
#endif
    }
    printf("%d\n", __builtin_signbit(root(-0.0f)) != 0);
    show(two_roots(4, 9));
    show(two_roots(4, -9));
    printf("\n");
}
