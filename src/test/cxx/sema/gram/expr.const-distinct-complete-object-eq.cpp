// RUN: %clang_cc1 -std=c++14 -fsyntax-only -verify %s
// expected-no-diagnostics
struct S { int x; };
S a, b;
constexpr bool ne(const int *p, const int *q) { return p != q; }
static_assert(ne(&a.x, &b.x), "");
