// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// [expr.const]/5.8: calling a virtual function on a non-constexpr object
// whose lifetime began outside the constant evaluation is not a constant
// expression.

struct A {
    constexpr virtual int f() const { return 1; }
};

A a_not_constexpr;
static_assert(a_not_constexpr.f() == 1); // expected-error {{static assertion expression is not an integral constant expression}} expected-note {{virtual function called on object 'a_not_constexpr' whose dynamic type is not constant}}
