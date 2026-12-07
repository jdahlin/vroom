// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
struct S { int x; };
constexpr int bad() { // expected-error {{never produces a constant expression}}
    S s;
    return __builtin_bit_cast(int, s); // expected-note {{indeterminate}}
}
static_assert(bad() == 0); // expected-error {{not an integral constant expression}} expected-note {{in call}}
