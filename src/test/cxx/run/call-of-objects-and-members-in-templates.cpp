// [over.call.object], [temp.dep]: objects, pointers to functions and members of
// the current instantiation called with dependent arguments.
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
template <class T> struct V {  T m;  T helper(T q) { return m + q; } static T st(T q) { return q * 2; } template <class U> U tm(U u) { return u + m; }
  auto dep(T k) { return helper(k) + st(k) + tm(k); }   };


struct Add { int k; int operator()(int a, int b) const { return a+b+k; } double operator()(double d) { return d*k; } template<class T> T operator()(T*p) const { return *p + k; } };
template <class F, class T> auto apply(F f, T t) { auto r = f(t, t); const auto &c = r; auto *p = &c; auto &&q = r; q = q + 1; return *p; }
template <class F> auto call0(F &f) { return f(2.5); }
int plus(int a, int b){ return a+b; }
struct H { Add a; int (*fp)(int,int); template <class T> int go(T t) { return a(t, 1) + fp(t, 2); } };
template <class T> int dep(T h) { return h.a(1, 2) + h.fp(3, 4); }
int main() { V<int> v{5}; V<long> w{6}; P("dep", v.dep(3), int(w.dep(4)));
  Add a{10}; P("i", a(1,2)); P("d", int(a(1.5) * 10)); int x = 5; P("i", a(&x));
  P("i", apply(a, 3)); P("i", apply(plus, 3)); P("i", apply(&plus, 4));
  P("d", int(call0(a) * 10)); P("i", Add{3}(4,5));
  H h{Add{1}, plus}; P("i", h.go(7)); P("i", dep(h)); P("i", h.a(1,1));
}
