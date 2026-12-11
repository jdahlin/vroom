// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [basic.link]/6: a block-scope function declaration in a member function
// whose class has a data member of the name declares the namespace's
// function: the member is ignored as declared outside the innermost
// enclosing namespace scope.
namespace A { struct S {}; void f(S); } // expected-note {{declared here}}
struct C {
  int f;
  void ok() { void f(); f(); }
  void test(A::S as) { void f(); f(as); } // expected-error {{too many arguments to function call}}
};
void f() {}
