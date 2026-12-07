// RUN: %clang_cc1 -std=c++14 -fsyntax-only -verify -verify-ignore-unexpected=note %s
constexpr int bad(int *p) { return *p; }
int a[bad(nullptr)]; // expected-error {{variable length array}}
