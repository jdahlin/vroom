// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// [expr.const]: a default member initializer's immediate invocation that is
// not a constant expression is ill-formed when used by a constructor.

consteval int bad(int x) { return x; }

struct S {
    int a = 1;
    int b = bad(a); // expected-error {{call to consteval function 'bad' is not a constant expression}} expected-note {{implicit use of 'this' pointer}} expected-note {{declared here}}
    S() {}          // expected-note {{in the default initializer of 'b'}}
};
