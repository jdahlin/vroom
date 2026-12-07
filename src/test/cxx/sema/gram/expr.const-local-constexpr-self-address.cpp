// RUN: %clang_cc1 -std=c++23 -fsyntax-only -verify %s
// [expr.const], [basic.life]/1: taking the address of a local constexpr
// variable in its own initializer.

void f(const int &n)
{
    constexpr int x = &x == &n; // expected-error {{constexpr variable 'x' must be initialized by a constant expression}} expected-note {{comparison between pointers to unrelated objects}}
    constexpr int y = &x == &y;
    static_assert(!y);
}
