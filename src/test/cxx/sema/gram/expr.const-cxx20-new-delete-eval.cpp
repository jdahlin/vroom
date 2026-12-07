// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify -verify-ignore-unexpected=note %s
// [expr.const]/5.18: C++20 single-object new/delete in constant expressions.
static_assert((delete new int, true));
static_assert((delete static_cast<int *>(nullptr), true));
int n;
static_assert((delete &n, true)); // expected-error {{not an integral constant expression}}
static_assert(*new bool(true)); // expected-error {{not an integral constant expression}}
