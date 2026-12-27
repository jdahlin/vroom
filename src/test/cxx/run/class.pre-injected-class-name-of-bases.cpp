// [class.pre]/2, [temp.local]/4: the injected-class-names of bases, one of
// two specializations used as a template-name too.
template <class T> struct Base { T t; };
template <class T> struct Derived : Base<int>, Base<char> {
};
struct D2 : Base<int>, Base<char> { Base<double> d; Base<int> *q; };
struct A { int x; struct In { int y; }; };
struct B : A { static int f(A *a) { return a->x; } B() {} };
namespace N { struct P { static int s() { return 4; } }; }
struct Q : N::P { static int t() { P p; (void)p; return P::s(); } };
int main() { D2 d; d.d.t = 2; A a{5}; if (B::f(&a) != 5) return 1; if (Q::t() != 4 || Q::P::s() != 4) return 2; return d.d.t != 2; }
