// RUN: %clang_cc1 -std=c++23 -fsyntax-only -verify -verify-ignore-unexpected=note %s
// [expr.const]/5.12: reading an extern reference variable with no preceding
// constant initialization is not a constant expression.
extern int &x;
constexpr int f() { return x; }
constexpr int y = f(); // expected-error {{constexpr variable 'y' must be initialized by a constant expression}}
