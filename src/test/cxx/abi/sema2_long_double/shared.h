/* long double and __float128 across a call: x87's in memory and st(0), the
   quad word in vector registers, classes of one, of two, mixed, unions,
   homogeneous aggregates and the ellipsis */
#include <stdarg.h>

using quad = __float128;
struct L {
    long double a;
};
struct L2 {
    long double a, b;
};
struct LI {
    long double a;
    int i;
};
union LU {
    long double a;
    double d;
};
struct Nested {
    L l;
};
struct Q {
    quad a;
};
struct Q2 {
    quad a, b;
};
struct Q4 {
    quad a, b, c, d;
};
struct QI {
    quad a;
    int i;
};

long double ld(long double a, int i, long double b, double d);
L one(L l, L m);
L2 two(int i, L2 l, long double x);
LI with_int(LI l);
LU in_union(LU u);
Nested nested(Nested n);
quad qd(quad a, int i, quad b, double d);
Q qone(Q q, Q r);
Q2 qtwo(int i, Q2 q, quad x);
Q4 qfour(Q4 q);
QI qint(QI q);
/* (more than the eight vector registers hold) */
quad many(quad a, quad b, quad c, quad d, quad e, quad f, quad g, quad h,
          quad i, quad j, Q2 last);
long double mixed(int n, ...);
