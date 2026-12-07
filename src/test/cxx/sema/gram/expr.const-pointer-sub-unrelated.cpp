// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
int a = 1, b = 2;
constexpr auto d = &a - &b; // expected-error {{must be initialized by a constant expression}}
