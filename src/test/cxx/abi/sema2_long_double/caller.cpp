//% skip when=os:emscripten why=__float128 is not a type on WebAssembly, in clang and in vcc: long double is
/* abi-cxx-x86_64: also built and run for x86-64 Linux */
/* vcc-skip-arm64: __float128 is x86-64's */
/* abi-vflags: -std=c++20 */
#include "shared.h"

extern "C" int printf(const char *, ...);

static void show(const char *what, long double v)
{
    printf("%s %.10Lf\n", what, v);
}
static void show(const char *what, quad v)
{
    printf("%s %.10Lf\n", what, (long double)v);
}

int main()
{
    show("ld", ld(1.5L, 2, 3.25L, 4.5));
    show("one", one(L{1}, L{2}).a);
    L2 t = two(3, L2{4, 5}, 6.5L);
    show("two", t.a);
    show("two", t.b);
    LI n = with_int(LI{7, 8});
    show("with_int", n.a);
    printf("%d\n", n.i);
    LU u;
    u.a = 9;
    show("union", in_union(u).a);
    show("nested", nested(Nested{{10}}).l.a);
    show("qd", qd(1.5, 2, 3.25, 4.5));
    show("qone", qone(Q{1}, Q{2}).a);
    Q2 q = qtwo(3, Q2{4, 5}, 6.5);
    show("qtwo", q.a);
    show("qtwo", q.b);
    Q4 f = qfour(Q4{1, 2, 3, 4});
    show("qfour", f.a * 1000 + f.b * 100 + f.c * 10 + f.d);
    QI i = qint(QI{7, 8});
    show("qint", i.a);
    printf("%d\n", i.i);
    show("many", many(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, Q2{11, 12}));
    show("mixed", mixed(2, 1, 2.0L, L2{3, 4}, (quad)5, Q2{6, 7}, 8.0, LI{9, 0},
                        1, 2.0L, L2{3, 4}, (quad)5, Q2{6, 7}, 8.0, LI{9, 0}));
}
