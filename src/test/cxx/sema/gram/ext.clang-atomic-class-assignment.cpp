// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [ext:clang_atomic] an atomic object of class type is assigned a value of
// its class (converted to it): the class's bytes are stored.
#pragma clang diagnostic ignored "-Wc11-extensions"
struct X {
  X(int);
  int n;
};
_Atomic(X) y = X(0);
void f() { y = X(0); }
void g(_Atomic(X) &r, X x) { r = x; }
