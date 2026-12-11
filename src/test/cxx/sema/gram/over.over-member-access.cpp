// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [over.over]/1: an overload set named through an object expression is
// resolved by a call only.
struct Y {
  static void f();
  static void f(int);
} y;
void (*r)() = y.f; // expected-error {{non-constant pointer to member function}}
