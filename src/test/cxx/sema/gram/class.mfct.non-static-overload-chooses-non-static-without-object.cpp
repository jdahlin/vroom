// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// CWG364: S::f('a') outside S chooses the non-static f(char), which has
// no object to be called on.
struct S {
  static void f(int);
  void f(char);
};
void g() {
  S::f('a'); // expected-error {{call to non-static member function without an object argument}}
  S::f(1);
}
