// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// C++14 [temp.arg.nontype]/1: a pointer to member argument is written as
// &C::m or is a null member pointer value; a constexpr variable holding
// &C::m is neither before C++17.
struct A { int m; };
template <int A::*> struct X {};
constexpr int A::*q = &A::m;
constexpr int A::*null = nullptr;
X<q> y; // expected-error {{non-type template argument is not a pointer to member constant}}
X<&A::m> z;
X<null> w;
