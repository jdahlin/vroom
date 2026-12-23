/* cxx-run-flags: -std=c++20 -fsema2 */
/* [expr.mptr.oper], [conv.mem], [expr.eq]/4: pointers to members of classes with one and several bases: held, converted, compared, passed */
extern "C" int printf(const char *, ...);
struct A { int i, j; int f() { return i; } int g() const { return j; } };
struct B { int k; int h(int x) { return k + x; } };
struct S : A { int s; };
struct T : A, B { int t; int both() { return i + k; } };
struct V { virtual void z() {} int v = 7; int n() { return v; } };
struct W : A { virtual int w() { return 1; } int z = 3; };
typedef int (A::*AF)(); typedef int (T::*TF)(int); typedef int (T::*TB)();
int A::*gd = &A::j; int A::*gn = nullptr; int V::*gv; int V::*gv2 = &V::v; AF gf = &A::f; TF gt = &B::h; TB gb = &T::both; TB gz;
struct H { int a; int A::*d; AF f; TF t; int V::*v; char c; }; H gh = {1, &A::i, &A::f, &B::h, &V::v, 'x'}; H gh0;
int takes(AF p, TF q, int A::*d, A &a, T &t) { return (a.*p)() * 100 + (t.*q)(1) * 10 + a.*d; }
TF gives(bool b) { return b ? &B::h : nullptr; } int A::*gived(bool b) { return b ? &A::j : nullptr; }
template <class C, int C::*P> int read(C &c) { return c.*P; }
int main() {
  A a{3, 4}; T t; t.i = 1; t.j = 2; t.k = 5; t.t = 6; V v; W w; w.i = 11; w.j = 12;
  printf("%d %d %d %d\n", a.*gd, gn == nullptr, gv == nullptr, v.*gv2); printf("%d %d %d\n", (a.*gf)(), (t.*gt)(2), (t.*gb)());
  printf("%d %d %d\n", !gz, gz == nullptr, gb != nullptr);
  printf("%d %d %d %d %d %c\n", gh.a, a.*gh.d, (a.*gh.f)(), (t.*gh.t)(3), v.*gh.v, gh.c); printf("%d %d %d %d\n", !gh0.d, !gh0.f, !gh0.t, !gh0.v);
  printf("%d\n", takes(&A::f, &B::h, &A::i, a, t)); printf("%d %d %d %d\n", (t.*gives(true))(4), !gives(false), a.*gived(true), !gived(false));
  int B::*bd = &B::k; int T::*td = bd; printf("%d %d\n", t.*td, (int)(td == &T::k)); int B::*bn = nullptr; td = bn; printf("%d\n", td == nullptr);
  int W::*wd = &A::j; printf("%d %d\n", w.*wd, wd == nullptr); int A::*an = nullptr; wd = an; printf("%d\n", wd == nullptr);
  int (T::*tf)() = &A::f; printf("%d\n", (t.*tf)()); int (S::*sf)() const = &A::g; S s; s.j = 9; printf("%d\n", (s.*sf)());
  int (W::*wf)() = gf; printf("%d\n", (w.*wf)()); H loc{}; printf("%d %d\n", !loc.d, !loc.v); int A::*arr[3] = {&A::i, nullptr}; printf("%d %d %d\n", a.*arr[0], !arr[1], !arr[2]);
  AF p1 = &A::f, p2 = p1; printf("%d %d\n", p1 == p2, p1 != nullptr); TF q1 = &B::h, q2 = nullptr; printf("%d %d\n", q1 == q2, q1 != q2); q2 = q1; printf("%d\n", (t.*q2)(8));
  printf("%d %d\n", read<A, &A::j>(a), (&t->*q2)(9)); constexpr int A::*cd = &A::j; const A ca{5, 6}; printf("%d\n", ca.*cd);
  auto l = [=, &t] { return (t.*q1)(1) + a.*gd; }; printf("%d\n", l()); }
