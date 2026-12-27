// RUN: %clang_cc1 -std=c++17 -fsyntax-only -verify %s
// [dcl.fct.default]: an ill-formed default argument is reported; the function
// stays declared.
int f(int x = 0, int y = UNDEFINED); // expected-error {{use of undeclared identifier}}
int v = f(0);
