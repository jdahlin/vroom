// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify -Wno-c11-extensions %s
// [ext:clang_atomic] _Atomic is no cv-qualifier of a function type
// ([dcl.fct]/1): after a member function's parameters clang ends the
// declarator before it.
struct B {
  void f() _Atomic; // expected-error {{expected ';' at end of declaration list}}
  int n;
};
B b;
typedef int (B::*fp)() _Atomic; // expected-error {{expected ';' after top level declarator}} expected-warning {{does not declare anything}}
