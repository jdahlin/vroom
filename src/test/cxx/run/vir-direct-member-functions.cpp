/* cxx-run-vflags: -fvir-cxx=only */
/* pointers to member functions built directly in VIR
   ([abi:member-function-pointers]): constants, virtual ones, this
   adjustments, comparisons, passing and returning, calls */
struct A {
    int a = 1;
    int get(int x) { return a + x; }
    int twice(int x) { return a + 2 * x; }
    virtual int who(int x) { return a + 100 + x; }
};
struct B {
    int b = 5;
    int own(int x) { return b + x; }
};
struct D : A, B {
    int who(int x) override { return a + 200 + x; }
};
using FA = int (A::*)(int);
using FD = int (D::*)(int);
struct Holder {
    FA f;
    int pad;
};
__attribute__((noinline)) FA pick(int n)
{
    if (n == 0)
        return nullptr;
    if (n == 1)
        return &A::get;
    if (n == 2)
        return &A::who;
    return &A::twice;
}
__attribute__((noinline)) int apply(D *d, FD f, int x) { return (d->*f)(x); }
__attribute__((noinline)) int applyA(A &a, FA f, int x) { return (a.*f)(x); }
__attribute__((noinline)) bool same(FA x, FA y) { return x == y; }
__attribute__((noinline)) bool differ(FA x, FA y) { return x != y; }
__attribute__((noinline)) bool set(FA x) { return static_cast<bool>(x); }
__attribute__((noinline)) FD widen(FA f) { return f; }
__attribute__((noinline)) FD widenB(int (B::*f)(int)) { return f; }
int main()
{
    D d;
    A a;
    if (applyA(a, pick(1), 3) != 4 || applyA(a, pick(2), 3) != 104)
        return 1;
    if (applyA(d, pick(2), 3) != 204 || applyA(d, pick(3), 3) != 7)
        return 2;
    if (set(pick(0)) || !set(pick(1)) || !set(pick(2)))
        return 3;
    if (!same(pick(0), nullptr) || !same(pick(2), &A::who))
        return 4;
    if (same(pick(1), pick(3)) || !differ(pick(1), nullptr))
        return 5;
    if (apply(&d, widen(pick(1)), 1) != 2 || apply(&d, widenB(&B::own), 1) != 6)
        return 6;
    Holder h{&A::twice, 0};
    FA f = h.f;
    if ((a.*f)(2) != 5)
        return 7;
    f = pick(1);
    FA g = {};
    if ((a.*f)(2) != 3 || g)
        return 8;
    return 0;
}
