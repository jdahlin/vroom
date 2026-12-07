// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
__attribute__((nonnull)) constexpr int f(const int *p) { return 0; }
constexpr int x = f(nullptr); // expected-error {{must be initialized by a constant expression}}
