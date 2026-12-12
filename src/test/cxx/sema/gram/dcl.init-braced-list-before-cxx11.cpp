// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// N2672: before C++11 a braced-init-list is only the initializer-clause
// of = (and the lists nested in one); anywhere else it is a syntax error.
// clang reads return {...} (with a warning) and a for-range-initializer
// as C++11's.
struct P { int a, b; };
P r() { return {1, 2}; } // expected-warning {{generalized initializer lists are a C++11 extension}}
P h() { P p = {1, 2}; return p; }
int k[] = {1, 2};
struct Q {
  int m;
  Q() : m{5} {} // expected-error {{expected '('}} expected-error {{expected member name or ';' after declaration specifiers}}
                // expected-error@-1 {{expected ';' after expression}} expected-warning@-1 {{expression result unused}}
};
