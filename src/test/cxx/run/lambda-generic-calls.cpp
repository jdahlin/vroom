// [expr.prim.lambda.closure]/3: generic lambdas, by auto parameters and by a
// template head, called with several types, nested, and in templates.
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
template <class F> int call2(F f) { return f(1) + (int)f(2.5); }
struct S { int m = 3; int go() { auto f = [this](auto x) { return m + x; }; return f(1) + (int)f(2L); } };
template <class T> int outer(T t) { auto g = [t](auto u) { return t + u; }; auto h = [&](auto u) { t += u; return t; }; return (int)g(1) * 100 + (int)g(2L) * 10 + (int)h(3); }
template <class T> struct V { T m; int go(T k) { auto f = [this, k](auto x) { return m + k + x; }; auto g = [=, *this](auto x) { return m - x; }; return (int)f(1) * 10 + (int)g(2L); } };
int main() {
  auto add = [](auto a, auto b) { return a + b; };
  P("add", add(1, 2), sizeof(add(1, 2LL)));
  int k = 4;
  auto cap = [k](auto a) { return a * k; }; auto ref = [&](auto a) { k += a; return k; };
  P("cap", cap(3), (int)cap(2L)); P("ref", ref(3), (int)ref(2L));
  P("call2", call2([](auto v) { return v * 2; })); S s; P("S", s.go()); P("outer", outer(5), outer(6L)); V<int> v{4}; P("V", v.go(2));
  auto tl = []<class T>(T a, T *b) { return a + *b; }; P("tl", tl(1, &k));
  auto nt = []<int N>(int (&a)[N]) { return N + a[0]; }; int arr[3]; arr[0] = 5; P("nt", nt(arr));
  auto rr = [](auto &&x) { return x + 1; }; P("rr", rr(k));
  auto pr = [](const auto &x, auto *p) { return x + *p; }; P("pr", pr(k, &k));
  auto nest = [&](auto a) { return [=](auto b) { return a + b + k; }(2); }; P("nest", nest(1));
  auto rec = [](auto self, int n) -> int { if (n <= 1) return 1; return n * self(self, n - 1); }; P("rec", rec(rec, 5));
  auto cur = [](auto a) { return [a](auto b) { return [a, b](auto c) { return a * 100 + b * 10 + c; }; }; }; P("cur", cur(1)(2)(3));
}
