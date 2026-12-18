// RUN: %clang_cc1 -std=c++17 -fsyntax-only -verify %s
// A declaration in error that is not parsed holds no name against a later
// declaration of it.
typedef void f() {} // expected-error {{function definition declared 'typedef'}}
void f(char) {}
