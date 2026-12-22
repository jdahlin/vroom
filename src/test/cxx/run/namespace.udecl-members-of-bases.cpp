// [namespace.udecl]/14, /17, /19, /20: members of (dependent) bases introduced in a class: hidden by its own of the
// same signature, called with the others, as typedef-names
extern "C" int printf(const char*, ...);
template <class T> struct Base { typedef T type; int v = 3; T twice(T x) { return x * 2; } int over(int) { return 1; } int over(int) const { return 2; } template <class U> int tm(U) { return 10; } protected: int prot() { return 77; } enum E { e1 = 4 }; };
template <class T> struct D : Base<T> { using typename Base<T>::type; using Base<T>::v; using Base<T>::twice; using Base<T>::over; using Base<T>::tm; using Base<T>::prot;
  int over(int) { return 5; } int tm(T, T) { return 30; }
  type go(type a) { return twice(a) + v; } int all() const { return over(1) + v; } int both() { return over(1) + tm('c') + tm(1, 2) + this->prot(); } };
struct S { int operator+(int) { return 1; } int m; static int st(int) { return 9; } };
struct R { int operator+(double) { return 2; } void operator=(int) {} };
template <class A, class B> struct Overloaded : A, B { using A::operator+; using B::operator+; };
struct N : S, R { using S::operator+; using R::operator+; using S::st; using S::m; using R::operator=; int k() { return m + st(1); } };
struct P1 { int f(int) { return 1; } int f(char) { return 2; } virtual int g(int) { return 3; } int g(int, int) { return 4; } };
struct P2 : P1 { using P1::f; int f(char) { return 22; } int g(int) override { return 33; } using P1::g; };
int main() {
  D<int> d; printf("%d %d %d %d\n", d.go(4), d.all(), d.both(), 0); 
  Overloaded<S, R> o; printf("%d %d\n", o + 1, o + 2.0);
  N n; n.m = 6; n = 3; printf("%d %d %d %d\n", n + 1, n + 1.5, n.k(), N::st(2));
  P2 p; printf("%d %d %d %d\n", p.f(1), p.f('a'), p.g(1), p.g(1, 2));
}
