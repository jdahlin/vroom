// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.base.init]/1: a ctor-initializer belongs to a constructor's
// definition; the grammar of a function-body allows it to any function.
int a;
void f() : a(242) { } // expected-error {{only constructors take base initializers}}
struct S { S(); int x; };
S::S() : x(1) {}
