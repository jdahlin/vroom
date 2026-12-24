/* cxx-run-flags: -fsema2 */
/* [class.inhctor.init]/1: a call of an inherited constructor with an ellipsis
   passes its arguments on.  clang makes such a call without a function; vcc
   calls one of the class that has a parameter for each argument, which its
   symbols show ([impl.sema2]) */
extern "C" int printf(const char*,...); extern "C" int vprintf(const char*, __builtin_va_list);
struct M { int v = 7; };
struct P { int a, b; };
struct A { int n; A(int k, const char *f, ...) { __builtin_va_list ap; __builtin_va_start(ap, f); n = k; vprintf(f, ap); __builtin_va_end(ap);} virtual ~A(){} virtual int g() { return n; } };
struct B : A { using A::A; M m; int z = 3; int g() override { return n + m.v + z; } };
struct C : B { using B::B; int w = 5; int g() override { return B::g() + w; } };
struct V { int s = 0; V(int n, ...) { __builtin_va_list ap; __builtin_va_start(ap, n); while (n--) s += __builtin_va_arg(ap, P).b; __builtin_va_end(ap); } };
struct W : V { using V::V; };
struct K { int s; constexpr K(int n, ...) : s(n) {} };
struct L : K { using K::K; int t = 2; };
constexpr L l(1, 2, 3); static_assert(l.s + l.t == 3);
template <class T> struct X : T { using T::T; };
int main() { B b(1, "%c %f %s\n", 'x', 4.0f, "hello"); A &a = b; printf("%d\n", a.g()); B c(2, "none\n"); printf("%d\n", c.g());
 B e(1, "%c %f %s\n", 'y', 5.0, "again"); C d(3, "%d %s\n", (short)8, "deep"); A &h = d; printf("%d\n", h.g());
 P p{1, 2}; W w(2, p, P{3, 4}); printf("%d\n", w.s); X<A> x(4, "%ld\n", 5L); printf("%d %zu\n", x.g(), sizeof(X<A>(1, "", 2)));
 auto q = new C(6, "%d\n", 9); printf("%d\n", q->g()); delete q; }
