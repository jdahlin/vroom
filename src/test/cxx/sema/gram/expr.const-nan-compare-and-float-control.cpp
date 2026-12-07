// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// expected-no-diagnostics
constexpr double nan = __builtin_nan("");
static_assert(!(nan == nan), "");
static_assert(nan != nan, "");
static_assert(!(nan < 1.0), "");
static_assert(!(nan > 1.0), "");
