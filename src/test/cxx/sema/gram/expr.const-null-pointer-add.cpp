// RUN: %clang_cc1 -std=c++14 -fsyntax-only -verify -verify-ignore-unexpected=note %s
constexpr bool f(int *p) { return (p + 1) == nullptr; }
static_assert(f(nullptr), ""); // expected-error {{not an integral constant expression}}
