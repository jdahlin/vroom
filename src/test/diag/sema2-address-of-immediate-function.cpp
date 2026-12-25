/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only -Wno-unused-value */
/* [expr.prim.id]/3: the address of an immediate function that no immediate
   invocation or constant expression around it takes */
consteval int one() { return 1; }
constexpr int ap(int (*f)()) { return f(); }
int (*p)() = one;
int nc = ap(one);
int rt(int (*f)()); int bad() { return rt(one); }
int (&r)() = one;
consteval int apply(int (*f)(), int) { return f(); }
int bad2(int n) { return apply(one, n); }
consteval auto give(int (*f)()) { return f; }
auto g = give(one);
void loc() { int (*q)() = one; auto k = one; static_assert(ap(one) == 1); }
template <class T> void t() { int (*q)() = one; int m = ap(one); }
template void t<int>();
