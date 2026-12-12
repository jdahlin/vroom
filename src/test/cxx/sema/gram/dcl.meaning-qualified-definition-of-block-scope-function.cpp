// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [dcl.meaning]/1, CWG 165: a function declared only at block scope is
// not nominable in its namespace; clang takes N::g's definition as that
// function's all the same.
namespace N {
  int f() { int g(int); return g(1); }
}
int N::g(int x) { return x; }
