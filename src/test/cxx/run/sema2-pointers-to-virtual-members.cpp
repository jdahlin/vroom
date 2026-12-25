/* cxx-run-flags: -std=c++20 -fsema2 */
/* [expr.mptr.oper]/6: pointers to virtual member functions call the final overrider, with class arguments and results */
extern "C" int printf(const char *, ...);
struct Big { long long a, b, c; }; struct N { int i; N(int i) : i(i) {} N(const N &n) : i(n.i) {} ~N() { printf("~N%d\n", i); } };
struct A { virtual int f(int x) { return x; } virtual int g(int x, double d) { return x + (int)d; } int a = 1; virtual Big big(Big b) { return b; } virtual N n(N p) { return N(p.i + a); } virtual int pure() = 0; int plain(int x) { return -x; } };
struct B { virtual int h(int x) { return x * 2; } int b = 5; };
struct D : A, B { int f(int x) override { return x + 100; } int h(int x) override { return x * 3 + b; } Big big(Big b) override { b.c = 9; return b; } int pure() override { return 42; } virtual int own() { return a + b; } };
struct P { int p = 8; }; struct Q : P { virtual int q() { return p; } };
int (A::*table[])(int) = {&A::f, &A::plain};
int call(A &a, int (A::*p)(int), int x) { return (a.*p)(x); }
int main() { D d; A &a = d; printf("%d %d %d\n", (a.*&A::f)(1), call(a, table[0], 2), call(a, table[1], 3)); int (A::*g)(int, double) = &A::g; printf("%d\n", (a.*g)(1, 2.5));
 Big (A::*big)(Big) = &A::big; Big r = (a.*big)({1, 2, 3}); printf("%d %d\n", (int)r.a, (int)r.c); { N (A::*n)(N) = &A::n; N m = (a.*n)(N(6)); printf("n %d\n", m.i); }
 int (A::*pu)() = &A::pure; printf("%d\n", (a.*pu)()); int (B::*h)(int) = &B::h; B &b = d; printf("%d\n", (b.*h)(4)); int (D::*dh)(int) = h; printf("%d\n", (d.*dh)(5)); int (D::*o)() = &D::own; printf("%d\n", (d.*o)());
 int (Q::*q)() = &Q::q; Q x; printf("%d %d\n", (x.*q)(), &A::f == table[0]); }
