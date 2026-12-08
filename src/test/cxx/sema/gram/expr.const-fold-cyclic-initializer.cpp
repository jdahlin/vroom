// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// expected-no-diagnostics
// [impl.clang] a fold reads a const variable's initializer; one that reads
// the variable again through another's is not constant, not an endless
// recursion
extern const double a, b;
const double a = b;
const double b = a;
static_assert(!__builtin_constant_p(a), "");
extern const int i, j;
const int i = j;
const int j = i;
static_assert(!__builtin_constant_p(i), "");
static_assert(!__builtin_constant_p(i + 1), "");
