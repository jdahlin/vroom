// RUN: %clang_cc1 -std=c++14 -fsyntax-only -verify %s
// expected-no-diagnostics
// [dcl.init]/17.6.3 of C++14: the converting constructor's temporary
// direct-initializes the object, by its move constructor (the implicit
// copy one is deleted by the rvalue reference member).
int n;
struct C {
  int &&r;
  C(int) : r(static_cast<int &&>(n)) {}
  C(C &&o) : r(static_cast<int &&>(o.r)) {}
};
C c = 1;
