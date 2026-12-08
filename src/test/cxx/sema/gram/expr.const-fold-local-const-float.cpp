// RUN: %clang_cc1 -std=c++20 -Wno-constant-evaluated -fsyntax-only -verify %s
// expected-no-diagnostics
// [impl.clang], [expr.const]: __builtin_constant_p folds a local non-static
// const float initialized with __builtin_is_constant_evaluated() to 0.0f.
#define fold(x) (__builtin_constant_p(x) ? (x) : false)

void g() {
  const float f = __builtin_is_constant_evaluated();
  static_assert(fold(f == 0.0f));
}
