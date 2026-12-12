// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [basic.scope.scope]/4, [namespace.udecl]/1 (cwg400): a variable a
// using-declaration introduces into a class conflicts with a different
// variable of the name there, the class's own or another base's.
struct A { int a; static int s; }; // expected-note {{target of using declaration}} expected-note 2 {{conflicting declaration}}
struct B { int a; static int s; }; // expected-note 2 {{target of using declaration}}
struct D : A, B {
  using A::a;
  using B::a; // expected-error {{target of using declaration conflicts with declaration already in scope}}
};
struct E : A {
  int a; // expected-note {{conflicting declaration}}
  using A::a; // expected-error {{target of using declaration conflicts with declaration already in scope}}
};
struct F : A, B {
  using A::s;
  using B::s; // expected-error {{target of using declaration conflicts with declaration already in scope}}
};
