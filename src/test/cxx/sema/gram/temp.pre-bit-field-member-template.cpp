// RUN: %clang_cc1 -std=c++98 -Wno-c++14-extensions -fsyntax-only -verify %s
// [temp.pre]/2, [class.bit]/1: a template declares no bit-field.
struct S {
  template <int I>
  static int f : I; // expected-error {{static member 'f' cannot be a bit-field}}
};
