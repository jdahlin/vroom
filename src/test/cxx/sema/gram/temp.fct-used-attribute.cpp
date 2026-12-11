// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [ext:gnu_attributes]: used on a function template.
template <typename T> void __attribute__((used)) foo() { T x = 1; (void)x; }
void bar() { foo<int>(); }
