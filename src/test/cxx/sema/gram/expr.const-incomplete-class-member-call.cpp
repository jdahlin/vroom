// RUN: %clang_cc1 -std=c++17 -fsyntax-only -verify %s
// [expr.const]/5.3: calling a constexpr member function defined in-class
// before the class definition is complete is an invocation of an undefined
// constexpr function.

struct S {
    static constexpr int f(S *) { return 1; } // expected-note {{declared here}}
    static constexpr int i = f(nullptr);      // expected-error {{constexpr variable 'i' must be initialized by a constant expression}} expected-note {{undefined function 'f' cannot be used in a constant expression}}
};
