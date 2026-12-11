// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify -Wno-c++14-extensions -Wno-c++11-extensions %s
// expected-no-diagnostics
// [temp.static]: static member variable templates of array type.
struct B {
  template<typename T> static T x[];
};
template<typename T> T B::x[] = { 1, 2 };
int a = sizeof(B::x<int>);
