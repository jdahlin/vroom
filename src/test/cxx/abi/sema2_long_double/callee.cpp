/* abi-vflags: -std=c++20 -fsema2 */
#include "shared.h"

long double ld(long double a, int i, long double b, double d)
{
    return a * 1000 + i * 100 + b * 10 + d;
}
L one(L l, L m) { return {l.a * 10 + m.a}; }
L2 two(int i, L2 l, long double x) { return {l.a * 10 + l.b, i + x}; }
LI with_int(LI l) { return {l.a * 2, l.i + 1}; }
LU in_union(LU u)
{
    u.a = u.a * 3;
    return u;
}
Nested nested(Nested n) { return {{n.l.a * 4}}; }
quad qd(quad a, int i, quad b, double d)
{
    return a * 1000 + i * 100 + b * 10 + d;
}
Q qone(Q q, Q r) { return {q.a * 10 + r.a}; }
Q2 qtwo(int i, Q2 q, quad x) { return {q.a * 10 + q.b, i + x}; }
Q4 qfour(Q4 q) { return {q.d, q.c, q.b, q.a}; }
QI qint(QI q) { return {q.a * 2, q.i + 1}; }
quad many(quad a, quad b, quad c, quad d, quad e, quad f, quad g, quad h,
          quad i, quad j, Q2 last)
{
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * i +
           10 * j + 100 * last.b;
}
long double mixed(int n, ...)
{
    va_list ap;
    va_start(ap, n);
    long double s = 0;
    for (int i = 0; i < n; i++) {
        s = s * 100 + va_arg(ap, int);
        s += va_arg(ap, long double);
        s += va_arg(ap, L2).b;
        s += (long double)va_arg(ap, quad);
        s += (long double)va_arg(ap, Q2).b;
        s += va_arg(ap, double);
        s += va_arg(ap, LI).a;
    }
    va_end(ap);
    return s;
}
