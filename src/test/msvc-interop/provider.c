/* Cross-compiler calls: registers, stack arguments, floating point and
   small aggregates in both directions. */
struct pair { int x, y; };
int combine(int a, int b, int c, int d, int e, int f)
{
    return a + 2*b + 3*c + 4*d + 5*e + 6*f;
}
double weighted(double a, double b, double c, double d, double e)
{
    return a + 2*b + 3*c + 4*d + 5*e;
}
struct pair adjust(struct pair p, int delta)
{
    p.x += delta;
    p.y -= delta;
    return p;
}
int callback(int (*fn)(int, int), int a, int b)
{
    return fn(a, b) + 1;
}
struct wide { long long x, y; };
struct wide widen(struct wide p, long long delta)
{
    p.x += delta;
    p.y -= delta;
    return p;
}
double mixed(int a, double b, int c, double d, int e, double f)
{
    return a + b + c + d + e + f;
}

/* Use each compiler's own va_list for the shared Microsoft x64 convention. */
#ifdef _MSC_VER
#include <stdarg.h>
#else
typedef __builtin_va_list va_list;
#define va_start __builtin_va_start
#define va_arg __builtin_va_arg
#define va_end __builtin_va_end
#endif
long long sum_variadic(int count, ...)
{
    va_list ap;
    long long total = 0;
    va_start(ap, count);
    for (int i = 0; i < count; ++i)
        total += va_arg(ap, int);
    va_end(ap);
    return total;
}
double sum_floats(int count, ...)
{
    va_list ap;
    double total = 0;
    va_start(ap, count);
    for (int i = 0; i < count; ++i)
        total += va_arg(ap, double);
    va_end(ap);
    return total;
}
