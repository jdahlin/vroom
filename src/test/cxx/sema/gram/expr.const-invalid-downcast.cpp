// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// expected-no-diagnostics
int a[2];
constexpr int *p = &*(a + 2);
static_assert(p == a + 2, "");
