// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.param], [class.bit].
template <int N> struct X0 { void f(); };
template <int N = 0> // expected-error {{cannot add a default template argument}}
void X0<N>::f() {}
struct S {
  static int x : 3; // expected-error {{static member}}
};
