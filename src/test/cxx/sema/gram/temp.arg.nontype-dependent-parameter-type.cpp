// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// A non-type argument for a parameter whose type is dependent: the
// default &n of template<class A, A B = &n> in X<A>, and B of type int *
// for the U-typed parameter of a template template-parameter's T<A, B>.
// Both are converted once an instantiation gives the type; deduction
// compares B's own type with the one deduced ([temp.deduct.type]/17).
int n, m;
template <typename A, A B = &n> struct X {};
template <typename A> void f(X<A>); // expected-note {{candidate function}}
template <typename A> void f(X<A, &m>); // expected-note {{candidate function}}
template <typename A, A B> void f(X<A, B>); // expected-note 2{{candidate function}}
template <template <typename U, U> class T, typename A, int *B> void f(T<A, B>); // expected-note 2{{candidate function}}
void g() {
  X<int *, &n> x; f(x); // expected-error {{call to 'f' is ambiguous}}
  X<int *, &m> y; f(y); // expected-error {{call to 'f' is ambiguous}}
}
