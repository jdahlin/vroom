// RUN: %clang_cc1 -std=c++23 -fsyntax-only -verify -verify-ignore-unexpected=note %s
// [expr.static.cast]/11, [expr.const]/5.7: downcasting an object of unknown
// origin (extern reference) is not a constant expression.
struct A {};
struct B : A {};
extern A &a;
constexpr B &t = (B &)a; // expected-error {{constexpr variable 't' must be initialized by a constant expression}}
