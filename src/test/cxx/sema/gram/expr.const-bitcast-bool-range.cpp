// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// [bit.cast]: a byte that is not a bool's value is not a constant expression.
constexpr bool bad = __builtin_bit_cast(bool, static_cast<unsigned char>(2)); // expected-error {{must be initialized by a constant expression}} expected-note {{cannot be represented in type 'bool'}}
constexpr bool ok = __builtin_bit_cast(bool, static_cast<unsigned char>(1));
static_assert(ok);
