// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.expl.spec]/16: an explicitly specialized member of a class
// specialization is one its template declares; X declares no constructor,
// so X<int>::X() names only the implicit one.
template <typename T> struct X { // expected-note {{attempt to specialize declaration here}}
  void f() {}
};
X<int> x;
template <> X<int>::X() {} // expected-error {{specialization of member 'X<int>::X' does not specialize an instantiated member}}
template <> void X<int>::f() {}
