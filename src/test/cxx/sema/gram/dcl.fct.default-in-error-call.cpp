// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [dcl.fct.default]: a call that needs a default argument whose
// declaration had an error is a follow-on of that error, which clang
// does not report again.
int f(int x = 0, int y = UNDEFINED); // expected-error {{use of undeclared identifier 'UNDEFINED'}}
int v = f(0);
int w = f(0, 1);
