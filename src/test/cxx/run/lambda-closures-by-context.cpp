// [expr.prim.lambda.closure]: a closure type in each context that numbers it:
// member initializers, default arguments, inline and static functions and
// variables, namespaces, nested lambdas and constant expressions.
extern "C" int putchar(int);
static void number(int n)
{
    if (n < 0) {
        putchar('-');
        n = -n;
    }
    if (n > 9)
        number(n / 10);
    putchar('0' + n % 10);
}
static void P(const char *name, int a = 0, int b = 0)
{
    for (; *name; name++)
        putchar(*name);
    putchar(' ');
    number(a);
    putchar(' ');
    number(b);
    putchar('\n');
}
struct A { int x = 1; int f = [] { return 5; }(); int h = [this] { return x + 1; }(); int g(int d = [] { return 6; }()) { return d; } };
inline int iv = [] { return 7; }();
int sv = [] { return 8; }();
int fd(int a, int d = [] { return 9; }()) { return a + d; }
int fd1() { return fd(1); }
template <class F> int call(F f) { return f(); }
template <class F> int call1(const F &f, int v) { return f(v); }
static int sf() { return [] { return 3; }(); }
static inline int sif() { return [] { return 4; }(); }
int two() { auto a = [](int, int) { return 1; }; auto b = [](int) { return 2; }; auto c = [](int) { return 3; }; return a(1,2) * 100 + b(1) * 10 + c(1); }
inline int two2() { auto a = [](int, int) { return 1; }; auto b = [](int) { return 2; }; auto c = [](int) { return 3; };auto d = [](int) { return 4; }; return a(1,2) * 1000 + b(1) * 100 + c(1)*10+d(1); }
namespace N { int q = [] { return 12; }(); inline int r() { return [] { return 13; }(); } struct Z { int w() { return [this] { return [this] { return k; }(); }(); } int k = 4; }; }
bool lt(int a, int b) { return [](int x, int y) { return x < y; }(a, b); }
struct T { int a, b; };
int byref() { T t{1, 2}; auto f = [&] { t.a++; T *p = &t; return p->a + t.b; }; int r = f(); auto g = [t] { return t.a * t.b; }; return r * 100 + g(); }
int recur(int n) { auto f = [&](int k) { if (k == 0) return 1; return k; }; return f(n); }
int refs() { int x = 1; int &r = x; auto f = [r]() mutable { r = 9; return r; }; auto g = [&r] { r = 7; return r; }; int a = f(), b = x, c = g(); return a * 100 + b * 10 + c; }
int condit(bool c) { int x = 4; auto f = [=] { return c ? x : -x; }; return f(); }
int stat() { static int s = 3; auto f = [] { return ++s; }; f(); return f(); }
int loop() { int sum = 0; for (int i = 0; i < 4; i++) { auto add = [&, i] { sum += i; }; add(); } return sum; }
constexpr int ce(int n) { auto sq = [](int v) { return v * v; }; return sq(n) + [n] { return n; }(); }
static_assert(ce(3) == 12);
constexpr auto gl = [](int v) { return v + 1; };
static_assert(gl(2) == 3);
int gu = gl(4);
int main() {
  A a; P("A", a.f, a.h); P("g", a.g()); P("iv", iv, sv); P("fd", fd1());
  P("call", call([] { return 21; }), call([&] { return a.x; }));
  int k = 5; P("call1", call1([k](int v) { return v + k; }, 3), call1([&k](int v) { return k = v; }, 4)); P("k", k);
  P("sf", sf(), sif()); P("two", two(), two2()); P("N", N::q, N::r()); N::Z z; P("z", z.w());
  P("lt", lt(1, 2), lt(2, 1)); P("byref", byref()); P("recur", recur(0), recur(3)); P("refs", refs()); P("cond", condit(true), condit(false));
  P("stat", stat(), loop()); P("ce", ce(4), gu);
  auto noex = []() noexcept { return 1; }; P("nx", noexcept(noex()), noexcept(a.g(1)));
  auto lr = [] () -> long long { return 1; }; P("lr", sizeof(lr()));
  auto cp = [k]() mutable { return k++; }; auto cq = cp; cp(); cp(); P("copy", cp(), cq());
}
