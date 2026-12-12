// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [expr.prim.paren]/1: a parenthesized address argument of a pointer
// non-type parameter is the address; before C++11 clang's extension.
struct X {} an_X;
template <X const *P> struct A2 { static X const *get() { return P; } };
A2<(&an_X)> *a; // expected-warning {{parentheses around address non-type template argument are a C++11 extension}}
A2<((&an_X))> b; // expected-warning {{parentheses around address non-type template argument are a C++11 extension}}
int f();
template <int (*F)()> struct B {};
B<(&f)> d; // expected-warning {{parentheses around address non-type template argument are a C++11 extension}}
X const *p = A2<&an_X>::get();
