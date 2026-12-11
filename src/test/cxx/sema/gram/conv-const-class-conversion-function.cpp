// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [conv.lval]: a class prvalue keeps its cv, so a const object calls no
// non-const conversion function.
struct D { operator int *(); }; // expected-note {{candidate}}
void f(const D cd, D d) {
  int *a = cd; // expected-error {{no viable conversion}}
  int *b = d;
}
