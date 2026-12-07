// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify -verify-ignore-unexpected=note %s
struct A { int a = 1; };
struct B : A { constexpr int f() const { return 2; } };
struct C : A { int c = 3; };
extern C c[2];
constexpr auto mp = static_cast<int (A::*)() const>(&B::f);
static_assert((c[0].*mp)() == 2, ""); // expected-error {{not an integral constant expression}}
