// RUN: %clang_cc1 -std=c++14 -fsyntax-only -verify %s
int arr[3];
constexpr bool f() { // expected-error {{never produces a constant expression}}
    int &r = arr[3]; // expected-note {{past-the-end}}
    (void)r;
    return true;
}
static_assert(f(), ""); // expected-error {{not an integral constant expression}} expected-note {{in call}}
