// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// expected-no-diagnostics
typedef bool v8b __attribute__((ext_vector_type(8)));
constexpr v8b bv = {true, false, true, false, false, false, false, true};
static_assert(__builtin_bit_cast(unsigned char, bv) == 0x85);
