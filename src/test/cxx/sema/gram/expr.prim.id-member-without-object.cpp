// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [expr.prim.id]/2, [class.mfct.non.static]/3: a static member function
// names its class's non-static data member with no object, and a nested
// class's member function calls an enclosing class's non-static member
// function with no object of it; static members and the nested class's
// own are fine.
class C {
public:
  static void sm() {
    sx = 0;
    x = 0; // expected-error {{invalid use of member 'x' in static member function}}
  }
  class NestedC {
  public:
    void f() {
      sx = 0;
      sm();
      g();
      m(); // expected-error {{call to non-static member function 'm' of 'C' from nested type 'NestedC'}}
    }
    void g();
  };
  int x;
  static int sx;
  void m();
};
struct S {
  static const volatile int cvi = 0;
};
