// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// expected-no-diagnostics
struct S { int a, b; };
constexpr S s{1, 2};
static_assert(&s.a < &s.b, "");
static_assert(&s.b > &s.a, "");
