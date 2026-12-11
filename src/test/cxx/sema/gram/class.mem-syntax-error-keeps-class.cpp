// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [impl.clang] a member-declaration with a syntax error is dropped: the
// class is completed without it and its other members are used.
struct L {
  L() : x(1) y(2) {} // expected-error {{expected '{' or ','}}
  int x, y;
  int f() { return x; }
};
int g(L &l) { return l.f(); }
