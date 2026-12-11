// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.ctor]: C++03 reports the implicit default constructor that
// value-initialization calls at the class; the expression is analysed on.
struct S { int &b; }; // expected-error {{requires an initializer}}
int m = S().b; // expected-note {{in value-initialization}}
