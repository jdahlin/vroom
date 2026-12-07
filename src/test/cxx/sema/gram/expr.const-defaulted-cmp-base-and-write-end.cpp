// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
struct B { int x; constexpr bool operator==(const B &) const = default; };
struct D : B { int y; constexpr bool operator==(const D &) const = default; };
static_assert(D{{1}, 2} == D{{1}, 2});
constexpr bool write_end() { // expected-error {{never produces a constant expression}}
    int a[2] = {1, 2};
    a[2] = 3; // expected-note {{assignment to dereferenced one-past-the-end pointer}}
    return true;
}
static_assert(write_end()); // expected-error {{not an integral constant expression}} expected-note {{in call}}
