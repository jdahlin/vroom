// RUN: %clang_cc1 -std=c++14 -fsyntax-only -verify -verify-ignore-unexpected=note %s
constexpr int x = ([]() { return 1; })(); // expected-error {{must be initialized by a constant expression}}
