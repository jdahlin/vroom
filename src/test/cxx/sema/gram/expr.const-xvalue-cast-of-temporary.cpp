// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// [expr.const]: a member of the temporary that static_cast<A &&> or
// const_cast<A &&> materializes from a constant prvalue is read in a
// constant expression; one from a call that is no constant is not.
struct A { int n; };
constexpr int a = static_cast<A &&>(A{1}).n;
constexpr int b = (const_cast<A &&>(A{123})).n;
static_assert(a == 1 && b == 123, "");
int g(); // expected-note {{declared here}}
constexpr int c = static_cast<A &&>(A{g()}).n; // expected-error {{constexpr variable 'c' must be initialized by a constant expression}} expected-note {{non-constexpr function 'g' cannot be used in a constant expression}}
