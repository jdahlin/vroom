// the C library's part of math-calls.cpp: there is no libm in these tests
int root_calls;
template <class T> static T root(T x)
{
    root_calls++;
    if (x != x || x < 0)
        return x - x + T(__builtin_nan(""));
    if (x == 0 || x == T(__builtin_inf()))
        return x;
    T r = x;
    for (int i = 0; i < 60; i++)
        r = (r + x / r) / 2;
    return r;
}
template <class T> static T larger(T x, T y)
{
    if (x != x || y > x)
        return y;
    return x;
}
template <class T> static T smaller(T x, T y)
{
    if (x != x || y < x)
        return y;
    return x;
}
template <class T> static T magnitude(T x)
{
    if (x < 0)
        return -x;
    return x + T(0);
}
extern "C" {
float sqrtf(float x) noexcept
{
    return root(x);
}
double sqrt(double x) noexcept
{
    return root(x);
}
float fminf(float x, float y) noexcept
{
    return smaller(x, y);
}
double fmin(double x, double y) noexcept
{
    return smaller(x, y);
}
float fmaxf(float x, float y) noexcept
{
    return larger(x, y);
}
double fmax(double x, double y) noexcept
{
    return larger(x, y);
}
float fabsf(float x) noexcept
{
    return magnitude(x);
}
double fabs(double x) noexcept
{
    return magnitude(x);
}
}
