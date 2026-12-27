// RUN: %clang_cc1 -std=c++17 -fsyntax-only -verify %s
// expected-no-diagnostics
// [temp.expl.spec]: a specialization of a member of an implicit instantiation
// replaces the one a class-scope explicit specialization gives it.
template<int> struct A {
 template<int> constexpr int f() const { return 1; }
 template<> constexpr int f<0>() const { return 2; }
};
template<> template<int> constexpr int A<0>::f() const { return 3; }
template<> template<> constexpr int A<0>::f<0>() const { return 4; }
static_assert(A<1>().f<1>() == 1, "");
static_assert(A<1>().f<0>() == 2, "");
static_assert(A<0>().f<1>() == 3, "");
static_assert(A<0>().f<0>() == 4, "");
