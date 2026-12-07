// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify -verify-ignore-unexpected=note %s
constexpr int &r = r; // expected-error {{must be initialized by a constant expression}}
static_assert(r == 0, ""); // expected-error {{not an integral constant expression}}
