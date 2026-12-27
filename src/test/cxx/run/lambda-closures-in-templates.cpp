// [temp.inst]: lambdas in function and class templates are made again for each
// specialization, with the captures and members of that one.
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
template <class T> T f1(T a, T b) {
  auto add = [](T x, T y) { return x + y; };
  auto cap = [a, &b](T z) mutable { b += z; a += 1; return a * b; };
  auto def = [=] { return a - b; };
  auto rdef = [&] { a++; return a; };
  T r = add(a, b) + cap(2) + def() + rdef();
  return r + a + b;
}
template <class T> struct V {
  T m; T n = [this] { return m * 2; }();
  T go(T k) { auto f = [this, k] { return m + k; }; auto g = [=] { return m - k; }; auto h = [&, x = k * 2] { m = x; return m; }; auto s = [*this] { return m; }; return f() * 1000 + g() * 100 + h() * 10 + s(); }
  T helper(T q) { return m + q; }
  T dep(T k) { return [&] { return helper(k); }(); }
  T nest(T k) { return [&] { return [=] { return this->m + k; }(); }(); }
};
template <class F> int apply(F f, int v) { return f(v); }
template <int N> int cst() { const int k = N; constexpr int j = N + 1; auto f = [=] { return k + j + N; }; return f(); }
template <class T> auto mk(T t) { return [t](T u) { return t * u; }; }
struct W { int w; int operator()(int x) const { return w + x; } };
template <class T> int obj(T t) { auto f = [t](int q) { return t(q); }; return f(3); }
template <class T> int obj2(const T &t) { auto f = [&](int q) { return t(q); }; return f(3); }
int main() {
  P("f1", f1(3, 4), (int)f1(3L, 5L)); V<int> v{5}; P("n", v.n); P("go", v.go(2)); P("dep", v.dep(3), v.nest(4));
  int k = 9; P("apply", apply([k](int x) { return x * k; }, 3), apply([&](int x) { k += x; return k; }, 3));
  P("cst", cst<3>(), cst<4>()); P("mk", mk(3)(4), mk(5L)(2)); P("obj", obj(W{4}), obj2(W{5}));
  P("lam", obj([k](int z) { return z - k; }), obj2([&](int z) { return z + k; }));
}
