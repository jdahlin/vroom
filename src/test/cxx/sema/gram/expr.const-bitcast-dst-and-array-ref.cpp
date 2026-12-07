// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify -verify-ignore-unexpected=note %s
union U { int a; float b; };
constexpr U u = __builtin_bit_cast(U, 0); // expected-error {{must be initialized by a constant expression}}
