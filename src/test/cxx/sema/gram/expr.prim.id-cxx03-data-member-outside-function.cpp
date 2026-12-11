// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [expr.prim]/10 of C++03: a non-static data member named outside a member
// function, with no object (a static member's initializer finds a::a), is
// ill-formed.
struct a {
  int a;
  static int sa;
};
a a;
int a::sa = a.a; // expected-error {{invalid use of non-static data member 'a'}}
