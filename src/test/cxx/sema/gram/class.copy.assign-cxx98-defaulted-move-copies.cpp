// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [impl.clang] before C++11 a defaulted move assignment copies its
// subobjects by their copy assignment operators with no overload
// resolution: A's operator= template (whose T&& would bind an lvalue
// better) is not instantiated (p28-cxx11.cpp).
#pragma clang diagnostic ignored "-Wc++11-extensions"
struct A {
  A &operator=(const A &);
  template <typename T> A &operator=(T &&) { return T::error; }
};
struct B : A {
  B &operator=(B &&);
};
B &B::operator=(B &&) = default;
