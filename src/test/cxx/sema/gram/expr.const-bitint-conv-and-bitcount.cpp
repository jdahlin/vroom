// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// expected-no-diagnostics
constexpr _BitInt(12) a = -5;
static_assert(static_cast<int>(a) == -5);
static_assert(__builtin_stdc_bit_width(static_cast<unsigned _BitInt(12)>(5)) == 3);
