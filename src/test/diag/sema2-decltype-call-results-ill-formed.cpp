/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.type.decltype]/2: the operand's own call (the right operand of its
   comma) may have an incomplete type or a deleted destructor, whatever the
   conversions of its arguments call after it was chosen; every other call
   in the operand is checked, substituted ones too */
struct Inc;
struct D {
    ~D() = delete;
};
struct A {
    operator int();
};
struct W {
    W(int);
};
template <class T> struct Lazy {
    typename T::missing m;
};
Inc h(int);
D hd(int);
Inc hw(W);
Inc two(int, int = 0);
Lazy<int> hl(int);
Inc (*pf)(int);
struct M {
    Inc m(int);
    D d(W);
    Inc operator()(int);
    Inc operator[](int);
    Inc operator+(int);
    Inc operator-();
};
M mk();
int ti(int);
int tl(const D &);
int e(...);

using T1 = decltype(h(A()));
using T2 = decltype(hd(A()));
using T3 = decltype(hw(3));
using T4 = decltype(hl(A()));
using T5 = decltype(pf(A()));
using T6 = decltype(mk().m(A()));
using T7 = decltype(mk().d(4));
using T8 = decltype(0, h(A()));
using T9 = decltype((h(A())));
using T10 = decltype(mk()(A()));
using T11 = decltype(mk()[A()]);
using T12 = decltype(mk() + A());
using T13 = decltype(-mk());
template <class F, class X> auto call(F f, X x) -> decltype(f(x));
using T14 = decltype(call(h, A()));
using T15 = decltype(two(A(), A()));

using E1 = decltype(h(1), 0);
using E2 = decltype(hd(A()), 0);
using E3 = decltype(tl(hd(A())));
using E4 = decltype(e(h(A())));
using E5 = decltype(hd(1), ti(A()));
using E6 = decltype(static_cast<const D &>(hd(1)));
using E7 = decltype(decltype(hd(A()), 1)());
using E8 = decltype(sizeof(hd(1)));
using E9 = decltype((void)hd(1));
using E10 = decltype(true ? hd(1) : hd(2));
template <class T> auto s(T t) -> decltype(hd(t), 1); char s(...);
static_assert(sizeof(s(A())) == 1);
template <class T> auto s2(T t) -> decltype(hd(t)); 
using E11 = decltype(s2(A()));
