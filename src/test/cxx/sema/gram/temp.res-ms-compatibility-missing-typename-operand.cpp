// RUN: %clang_cc1 -std=c++98 -fms-compatibility -fsyntax-only -verify %s
// [temp.res]: -fms-compatibility takes a dependent type name without
// typename where a type-id may stand, not as an expression's operand.
struct B { typedef int t; };
int x;
template <typename T> void g1() { T::t * x; } // expected-error {{missing 'typename' prior to dependent type name 'B::t'}}
template <typename T> void g2() { int y = T::t(1); } // expected-error {{missing 'typename' prior to dependent type name 'B::t'}}
void j() {
  g1<B>(); // expected-note {{in instantiation of function template specialization 'g1<B>' requested here}}
  g2<B>(); // expected-note {{in instantiation of function template specialization 'g2<B>' requested here}}
}
