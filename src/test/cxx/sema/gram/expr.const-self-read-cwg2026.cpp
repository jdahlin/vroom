// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
constexpr int x = x; // expected-error {{must be initialized by a constant expression}}
