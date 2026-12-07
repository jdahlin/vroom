// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// expected-no-diagnostics
struct B { virtual int f() const { return 1; } };
struct D : B { constexpr int f() const override { return 2; } };
constexpr D d{};
constexpr const B &b = d;
static_assert(b.f() == 2);
