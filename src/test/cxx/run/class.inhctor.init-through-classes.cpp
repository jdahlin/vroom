// [class.inhctor.init]/1: constructors inherited through two classes, from dependent bases, with default arguments,
// members and bases initialized around them
extern "C" int printf(const char*, ...);
struct M { int v; M(int k = 7) : v(k) { printf("M%d ", k); } ~M() { printf("~M%d ", v); } };
struct A { int a; long b; A(int x) : a(x), b(1) { printf("A(%d) ", x); } A(int x, long s, double d = 2.5) : a(x), b((long)(d * 2)) { printf("A(%d,%ld) ", x, s); } explicit A(M &&m, M &n) : a(m.v), b(n.v) {} protected: A(char) : a(0), b(0) {} };
struct B : A { using A::A; M m; int k = 5; B(int x) : A(x, 77), m(1) {} };
struct C : B { using B::B; M n{3}; };
template <class T> struct T1 : T { using T::T; int extra = 1; int sum() { return this->a + (int)this->b + extra; } };
template <class T> struct H { T t; constexpr H(T x) : t(x) {} H(T x, int y) : t(x + y) {} };
template <class T> struct T2 : H<T> { using H<T>::H; using Base = H<T>; T get() { return this->t; } };
template <class T> struct T3 : H<T> { using Base = H<T>; using Base::Base; };
struct K : H<int> { using H<int>::H; };
constexpr K ck(4); static_assert(ck.t == 4);
int main() {
  { B b(2, 2); printf("%d %ld %d %d\n", b.a, b.b, b.m.v, b.k); }
  { C c(9); printf("%d %ld %d %d %d\n", c.a, c.b, c.m.v, c.k, c.n.v); }
  { C c(3, 8, 4.0); printf("%ld\n", c.b); }
  { M p(4), q(6); C c(M(4), q); printf("%d %ld\n", c.a, c.b); }
  { T1<A> t(1, 6); printf("%d\n", t.sum()); }
  { T2<int> t(5), u(5, 6); T3<long> w(7, 8); printf("%d %d %ld\n", t.get(), u.get(), w.t); }
}
