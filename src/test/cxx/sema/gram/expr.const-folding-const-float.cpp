// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// expected-no-diagnostics
const float f = __builtin_is_constant_evaluated();
static_assert(__builtin_constant_p(f == 1.0f) ? (f == 1.0f) : (f == 1.0f));
