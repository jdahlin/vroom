// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [namespace.udecl]/15: a base's operator= that a using-declaration names,
// whose parameter is const Derived& as the implicit copy assignment
// operator's, is hidden by it: d = d calls the implicit one.
struct Derived;
struct Base {
  void operator=(const Derived &);
};
struct Derived : Base {
  using Base::operator=;
};
void f(Derived d) { d = d; }
