#include "shapes.h"
int A::get(int x) { return a + x; }
int A::who(int x) { return a + 100 + x; }
int B::own(int x) { return b + x; }
int D::who(int x) { return a + 200 + x; }
int D::own(int x) { return b + 300 + x; }
FA pick(int n)
{
    if (n == 0)
        return nullptr;
    if (n == 1)
        return &A::get;
    return &A::who;
}
FD pick_second(int n)
{
    int (B::*f)(int) = nullptr;
    if (n)
        f = &B::own;
    return f;
}
int apply(D *d, FD f, int x) { return (d->*f)(x); }
bool same(FA x, FA y) { return x == y; }
bool set(FA x) { return static_cast<bool>(x); }
