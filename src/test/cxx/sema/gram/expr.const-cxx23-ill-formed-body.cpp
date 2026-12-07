// RUN: %clang_cc1 -std=c++23 -fsyntax-only -verify %s
constexpr int bad() {
    return undeclared_name; // expected-error {{use of undeclared identifier}}
}
constexpr int x = bad(); // expected-error {{must be initialized by a constant expression}}
