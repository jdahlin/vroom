// RUN: %clang_cc1 -std=c++14 -fsyntax-only -verify %s
constexpr const int *make() {
    int local = 5;
    return &local;
}
constexpr const int *q = make(); // expected-error {{must be initialized by a constant expression}}
