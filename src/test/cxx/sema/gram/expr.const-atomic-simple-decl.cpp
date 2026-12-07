// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// expected-no-diagnostics
struct S { _Atomic(int) a; };
constexpr S s = {7};
static_assert(s.a == 7, "");
