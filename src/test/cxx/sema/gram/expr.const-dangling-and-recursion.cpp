// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
constexpr const int *dangling() {
    int x = 1;
    return &x;
}
constexpr const int *p = dangling(); // expected-error {{must be initialized by a constant expression}}
