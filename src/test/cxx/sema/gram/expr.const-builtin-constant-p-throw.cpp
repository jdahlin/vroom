// RUN: %clang_cc1 -std=c++11 -fcxx-exceptions -fsyntax-only -verify -verify-ignore-unexpected=note %s
static_assert(__builtin_constant_p(1) ? (true ? throw 0 : 4) : 4, ""); // expected-error {{not an integral constant expression}}
