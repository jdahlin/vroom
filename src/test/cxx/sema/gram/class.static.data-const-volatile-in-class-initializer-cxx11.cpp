// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// [class.static.data]/4 since C++11: an in-class initializer needs a
// constexpr member (an integral const one aside), which a volatile one
// cannot be.
class C {
  static const volatile int cvi = 0; // expected-error {{static const volatile data member must be initialized out of line}}
  static const int i = 0;
};
