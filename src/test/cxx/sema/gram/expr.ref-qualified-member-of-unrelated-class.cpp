// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [expr.ref]/6, [class.member.lookup]: a qualified member of a class the
// object's class does not derive from is no member of it.
struct base { void x() {} };
struct sub : base {};
struct bad { int x(); };
void fun() {
  sub a;
  a.base::x();
  a.bad::x(); // expected-error {{'bad::x' is not a member of class 'sub'}}
}
