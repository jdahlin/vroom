// RUN: %clang_cc1 -std=c++23 -fsyntax-only -verify -verify-ignore-unexpected=note %s
struct R { int *p; };
consteval int *begin(R r) { return r.p; }
int *end(R r);
void f() {
    R r{nullptr};
    for (int n : r) {} // expected-error {{call to consteval function}}
}
