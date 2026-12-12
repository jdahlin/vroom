// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// [expr.prim.id]/2: only a non-static data member may be named without an
// object in an unevaluated operand; a non-static member function's name
// with no this is ill-formed there too.
class Outer {
  int x;
  static int sx;
  int f();
  class Inner {
    static char a[sizeof(x)];
    static char b[sizeof(sx)];
    static char c[sizeof(f)]; // expected-error {{call to non-static member function without an object argument}}
  };
};
