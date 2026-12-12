// RUN: %clang_cc1 -std=c++98 -Wno-c++11-extensions -fsyntax-only -verify %s
// [dcl.spec.auto]/4, [dcl.type.auto.deduct]: a static data member whose
// type has a placeholder deduces it from its initializer, which it needs.
struct S {
  static const auto a; // expected-error {{declaration of variable 'a' with deduced type 'const auto' requires an initializer}}
  static const auto b = 0;
  static const int c;
};
const int S::b;
const auto S::c = 0;
