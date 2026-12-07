// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify -verify-ignore-unexpected=note %s
// [expr.const]/5.14: C++20 dynamic_cast in constant expressions.
struct A { int a = 1; virtual void f() {} };
struct B { int b = 2; virtual void g() {} };
struct C : A, B {};
struct D : A {};

constexpr C c{};
constexpr D d{};

static_assert(dynamic_cast<const C *>(static_cast<const A *>(&c)) == &c);
static_assert(dynamic_cast<const B *>(static_cast<const A *>(&d)) == nullptr);
static_assert(dynamic_cast<const void *>(static_cast<const B *>(&c)) == &c);
constexpr int bad = (dynamic_cast<const B &>(static_cast<const A &>(d)), 0); // expected-error {{must be initialized by a constant expression}}
