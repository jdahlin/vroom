// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [expr.new]: a friend's allocation function is analysed, so a placement
// new it does not match is ill-formed.
typedef __SIZE_TYPE__ size_t;
struct C {
  friend void *operator new(size_t, C) throw(); // expected-note {{candidate}}
};
C c;
void *p = new (c, 1) int; // expected-error {{no matching function}}
// ... and a friend's redeclaration counts once
void *operator new(size_t, int) throw(); // expected-note {{candidate}}
struct D { friend void *operator new(size_t, int) throw(); };
void *q = new (1, 2) int; // expected-error {{no matching function}}
