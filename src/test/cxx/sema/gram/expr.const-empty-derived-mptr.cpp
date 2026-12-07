// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// expected-no-diagnostics
struct B { constexpr int f() const { return 1; } };
struct D : B {};
constexpr D d{};
constexpr auto mp = &B::f;
static_assert((d.*mp)() == 1, "");
