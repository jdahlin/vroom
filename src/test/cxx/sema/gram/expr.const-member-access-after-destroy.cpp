// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// [basic.life]/6, [expr.const]/5.8: reading or writing a member of an object
// whose lifetime has ended is not a constant expression.

struct S {
    int x = 0;
    constexpr ~S() {}
};

constexpr bool f()
{
    S s; // expected-note {{declared here}}
    s.~S();
    s.x = 1; // expected-note {{assignment to object outside its lifetime}}
    return true;
}
static_assert(f()); // expected-error {{static assertion expression is not an integral constant expression}} expected-note {{in call to 'f()'}}
