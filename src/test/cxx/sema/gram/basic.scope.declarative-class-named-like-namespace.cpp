// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [basic.scope.declarative]/4: a namespace's name redeclared as a
// variable or a class in the same scope is ill-formed, and the ill-formed
// variable leaves the name the namespace's.
namespace A { // expected-note 2 {{previous definition is here}}
  int A;
}
int A; // expected-error {{redefinition of 'A' as different kind of symbol}}
class A; // expected-error {{redefinition of 'A' as different kind of symbol}}
namespace B {} // expected-note {{previous definition is here}}
struct B {}; // expected-error {{redefinition of 'B' as different kind of symbol}}
int g() { return A::A; }
