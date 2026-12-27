/* diag-vxx-flags: -std=c++20  -fsyntax-only */
/* [class.access]/6: a template-head's requires-clause names private members
   for the member or friend it declares alone */
template <class A, class B> concept Same = __is_same(A, B);
class C {
    struct P {};
    template <class A> requires Same<A, P> int f(A);
};
template <class A> requires Same<A, C::P> void f(A) {}
template <class A> requires Same<A, C::P> struct E {};
template <class A> requires requires(A a, C::P p) { a; } int g(A);
template <Same<C::P> A> int h(A);
