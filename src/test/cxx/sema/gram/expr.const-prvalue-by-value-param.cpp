// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
constexpr const int &ret_param(int a) { return a; }
constexpr int x = ret_param(0); // expected-error {{must be initialized by a constant expression}}
