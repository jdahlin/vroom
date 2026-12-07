// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
struct S {
    virtual int f() const { return 1; }
};
constexpr S s{};
static_assert(s.f() == 1, ""); // expected-error {{not an integral constant expression}}
