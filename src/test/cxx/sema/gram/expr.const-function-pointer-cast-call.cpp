// RUN: %clang_cc1 -std=c++17 -fsyntax-only -verify %s
// [expr.call]/6, [expr.const]/5.8: calling a function through a function
// pointer cast to an incompatible function type is not a constant expression,
// even when folding an array bound.

constexpr int f() { return 1; }
using DoubleFn = double (*)();
using IntFn = int (*)();

int a[static_cast<int>(DoubleFn(f)())]; // expected-error {{variable length array}} expected-warning {{variable length arrays in C++ are a Clang extension}}
int b[static_cast<int>(IntFn(f)())];
