// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [dcl.fct.default]/9 (cwg26): a copy constructor's further parameter of
// its class, defaulted to an lvalue of the class, copies it with that same
// constructor, whose default argument it needs again.  An lvalue reference
// parameter binds to it directly.
struct C {
  static C &f();
  C(const C &, C = f()); // expected-error {{recursive evaluation of default argument}} expected-note {{default argument used here}}
};
struct D {
  static D &f();
  D(const D &, const D & = f());
};
