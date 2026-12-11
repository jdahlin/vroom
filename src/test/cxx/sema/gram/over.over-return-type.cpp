// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [over.over]/1: no function of the set has the target return type.
int f(double); // expected-note {{type mismatch}}
double f(int); // expected-note {{different return type}}
int (*p)(int) = &f; // expected-error {{does not match required type}}
