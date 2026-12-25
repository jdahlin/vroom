/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [expr.prim.id]: an immediate function named without &, converted to a
   pointer or bound to a reference, is no more allowed than with it */
consteval int c() { return 1; }
int (*p)() = c;
int (&r)() = c;
auto a = c;
auto &b = c;
void take(int (*)()); void taker(int (&)());
template <class T> consteval int t() { return 1; }
int (*tp)() = t<int>;
int (&tr)() = t<int>;
template <class T> constexpr int h() { int (&x)() = c; return x(); }
int hh = h<int>();
constexpr int (*cp)() = c;
struct S { consteval int m() { return 1; } static consteval int s() { return 1; } };
int (&sr)() = S::s;
int (*sp)() = S::s;
template <class F> void fwd(F &&); template <class F> void val(F);
void i() { fwd(c); val(c); val(t<int>); }
template <class T> constexpr bool within(T i) { return __builtin_is_within_lifetime(&i); }
bool (&wr)(int) = within<int>;
bool (*wp)(int) = within<int>;
consteval int inside() { int (*p)() = c; int (&r)() = c; return p() + r(); }
static_assert(inside() == 2);
static_assert(c() == 1 && t<int>() == 1);
using D = decltype(c); decltype(fwd(c)) *dd();
void g() { take(c); taker(c); }
