/* abi-cxx-x86_64: also built and run for x86-64 Linux (vcc-abi.py) */
/* abi-vflags: -fvir-cxx=only */
#include <stdio.h>

#include "shared.h"

static void show(const char *name, I4 v)
{
    printf("%s %d %d %d %d\n", name, v[0], v[1], v[2], v[3]);
}

int main()
{
    I4 a = {1, 2, 3, 4};
    I4 b = {10, 20, 30, 40};
    I2 p = {5, 6};
    I2 q = {7, 8};
    show("add", vadd(a, b));
    I2 r = vpair(1, p, 2.0, q);
    printf("pair %d %d\n", r[0], r[1]);
    printf("many %d\n", vmany(a, b, a, b, a, b, a, b, 9, a, q));
    One o = {a};
    show("one", one(o, 100).v);
    Two t = {a, {1, 2, 3, 4}};
    Two u = two(t, t);
    show("two", u.a);
    printf("two f %g %g\n", u.b[0], u.b[3]);
    Four f = {a, b, a, b};
    Four g = {b, a, b, a};
    Four s = four(1, f, g, f);
    show("four a", s.a);
    show("four b", s.b);
    show("four c", s.c);
    show("four d", s.d);
    Short h = {p, q};
    Short i = shorts(h, h);
    printf("short %d %d %d %d\n", i.a[0], i.a[1], i.b[0], i.b[1]);
    Five v = {a, b, a, b, a + b};
    Five w = five(v);
    show("five a", w.a);
    show("five e", w.e);
    return 0;
}
