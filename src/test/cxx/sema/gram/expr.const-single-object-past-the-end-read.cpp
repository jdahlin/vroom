// RUN: %clang_cc1 -std=c++14 -fsyntax-only -verify -verify-ignore-unexpected=note %s
constexpr int read_past() { // expected-error {{never produces a constant expression}}
    int x = 1;
    int *p = &x + 1;
    return *p;
}
static_assert(read_past() == 0, ""); // expected-error {{not an integral constant expression}}
