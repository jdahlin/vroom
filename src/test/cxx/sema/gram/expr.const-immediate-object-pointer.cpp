// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// expected-no-diagnostics
struct S {
    int b = 42;
    consteval const S *operator->() const { return this; }
};
constexpr S s{};
constexpr int v = s->b;
static_assert(v == 42);
