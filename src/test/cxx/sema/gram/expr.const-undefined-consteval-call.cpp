// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// [expr.const]/5.3: calling an undefined consteval function or constructor
// is not a constant expression.

consteval int undef_fn(); // expected-note {{declared here}}
struct UndefCtor {
    consteval UndefCtor(int); // expected-note {{declared here}}
};

int a = undef_fn();  // expected-error {{call to consteval function 'undef_fn' is not a constant expression}} expected-note {{undefined function 'undef_fn' cannot be used in a constant expression}}
UndefCtor b(0);      // expected-error {{call to consteval function 'UndefCtor::UndefCtor' is not a constant expression}} expected-note {{undefined constructor 'UndefCtor' cannot be used in a constant expression}}
