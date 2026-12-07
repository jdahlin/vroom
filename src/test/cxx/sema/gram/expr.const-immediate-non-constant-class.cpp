// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
struct S { int x; };
consteval S make(int n) { return S{n}; }
void f(int n) {
    S s = make(n); // expected-error {{call to consteval function}}
}
