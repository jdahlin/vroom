// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [expr.unary.op]/3.1, [class.union.anon]/1: a variant member of an
// anonymous union is a member of the enclosing class, so &A::n has type
// int A::* (cwg1800).
struct A {
  int x;
  union {
    int n;
  };
};
template <class T, class U> struct same { static const int v = -1; };
template <class T> struct same<T, T> { static const int v = 1; };
int a[same<__decltype(&A::n), int A::*>::v];
int b = sizeof(&A::n);
