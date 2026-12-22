/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.mem], [temp.mem.func], [temp.mem.class], [temp.static], [temp.class.spec.mfunc]:
// members of class templates and member templates of every kind defined outside their
// classes, the template-heads with names of their own; clang prints the same
extern "C" int printf(const char *, ...);
template <class T> struct A {
    template <class U> int f(U u);
    template <class U> static int s(U u);
    template <class U> A(U u, int);
    A() {}
    struct B; struct C { struct D; int n; int c(T); };
    template <class U> struct E { int e(U); static int v; };
    template <class U> struct F;
    template <class U> struct F<U *> { int g(); };
    template <class U> static int w;

    template <class U> A &operator<<(U u);
    int n = 1;
};
template <class X> template <class Y> int A<X>::f(Y y) { return sizeof(X) * 100 + sizeof(Y) + n; }
template <class X> template <class Y> int A<X>::s(Y y) { X x{}; return sizeof(x) * 100 + sizeof(y); }
template <class X> template <class Y> A<X>::A(Y y, int k) : n(k + sizeof(Y)) {}
template <class X> struct A<X>::B { X x; template <class Z> int h(Z z) { return sizeof(X) * 10 + sizeof(Z); } int k(); };
template <class X> int A<X>::B::k() { return sizeof(x) + 40; }
template <class X> struct A<X>::C::D { X d; };
template <class X> int A<X>::C::c(X x) { D d{x}; return d.d + 1; }
template <class X> template <class Y> int A<X>::E<Y>::e(Y y) { return v + sizeof(X) + sizeof(y); }
template <class X> template <class Y> int A<X>::E<Y>::v = sizeof(X) * 1000;
template <class X> template <class Y> struct A<X>::F { X x; Y y; int m() { return sizeof(*this); } };
template <class X> template <class Y> int A<X>::F<Y *>::g() { return sizeof(X) * 7 + sizeof(Y); }
template <class X> template <class Y> int A<X>::w = sizeof(X) + 3 * sizeof(Y);
template <class X> template <class Y> A<X> &A<X>::operator<<(Y y) { n += y; return *this; }
template <class T> struct P { int a(); };
template <class T> struct P<T *> { int a(); static int b; struct In { int i(); }; template <class U> int m(U); };
template <class T> int P<T>::a() { return 1; }
template <class T> int P<T *>::a() { P<T *> p; return 2 + p.b; }
template <class T> int P<T *>::b = sizeof(T);
template <class T> int P<T *>::In::i() { return 9 + sizeof(T); }
template <class T> template <class U> int P<T *>::m(U) { return sizeof(T) * 3 + sizeof(U); }
struct N { template <class T> struct G; template <class T> struct G<T &>; template <class T> int q(T); template <class T> static T z; };
template <class T> struct N::G { int r(); };
template <class T> int N::G<T>::r() { return sizeof(T); }
template <class T> struct N::G<T *> { int r() { return 77; } };
template <class T> T N::z = T(5);
namespace ns { template <class T> struct H; template <class T> int nf(T); struct K { template <class... A> int va(A... a); }; }
template <class T> struct ns::H { int h; };
template <class T> struct ns::H<P<T>> { int h[3]; };
template <class T> int ns::nf(T t) { return t + 1; }
template <class... A> int ns::K::va(A... a) { return (a + ... + 0); }
int main() {
    A<char> a; int r = 0;
    printf("%d %d\n", a.f(1L), A<int>::s('c'));
    A<char> a2(3L, 4); printf("%d\n", a2.n);
    A<short>::B b; printf("%d %d\n", b.h(3L), b.k());
    A<short>::C c; printf("%d\n", c.c(4));
    A<short>::E<int> e; printf("%d\n", e.e(4));
    A<short>::F<int> f; printf("%d\n", f.m());
    A<short>::F<int *> g; printf("%d\n", g.g());
    printf("%d\n", A<short>::w<long>);
    (a << 3L) << (char)97; printf("%d\n", a.n);
    P<int> p; P<long *> q; P<long *>::In in; printf("%d %d %d %d\n", p.a(), q.a(), in.i(), q.m('c'));
    N::G<int> gg; N::G<int *> gp; printf("%d %d %d\n", gg.r(), gp.r(), N::z<int>);
    printf("%d %d %d %d\n", (int)sizeof(ns::H<int>), (int)sizeof(ns::H<P<int>>), ns::nf(3), ns::K().va(1, 2, 3));
}
