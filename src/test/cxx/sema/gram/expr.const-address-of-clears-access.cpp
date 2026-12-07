// RUN: %clang_cc1 -std=c++14 -fsyntax-only -verify %s
// expected-no-diagnostics
struct S {
    int a;
    constexpr const int *addr() const { return &a; }
};
extern S s;
static_assert(s.addr() == &s.a, "");
