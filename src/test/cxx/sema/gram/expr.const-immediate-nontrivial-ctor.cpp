// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// expected-no-diagnostics
struct S {
    int x;
    consteval S(int v) : x(v) {}
    constexpr ~S() {}
};
void f() { S s(1); }
