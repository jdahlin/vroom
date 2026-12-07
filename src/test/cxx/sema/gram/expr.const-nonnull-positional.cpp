// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
constexpr int c = 0;
__attribute__((nonnull(2))) constexpr int f(const int *, const int *) { return 0; }
constexpr int ok = f(nullptr, &c);
constexpr int bad = f(&c, nullptr); // expected-error {{must be initialized by a constant expression}}
