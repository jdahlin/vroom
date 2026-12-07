// RUN: %clang_cc1 -std=c++23 -fsyntax-only -verify %s
extern int &r;
constexpr int *p = &r; // expected-error {{must be initialized by a constant expression}}
