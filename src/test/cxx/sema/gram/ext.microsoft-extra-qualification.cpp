// RUN: %clang_cc1 -std=c++98 -fms-extensions -fsyntax-only -verify %s
// [ext:microsoft_declspec] in Microsoft mode a member declaration
// qualified by its own class is accepted with a warning, as if
// unqualified; at block scope it stays ill-formed.
class C {
  C::C(); // expected-warning {{extra qualification on member 'C'}}
  void C::g(); // expected-warning {{extra qualification on member 'g'}}
  static int C::s; // expected-warning {{extra qualification on member 's'}}
  void f() { void C::g(); } // expected-error {{definition or redeclaration of 'g' not allowed inside a function}}
};
