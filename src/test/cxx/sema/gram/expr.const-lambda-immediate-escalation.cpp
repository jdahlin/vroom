// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify -verify-ignore-unexpected=note %s
// P2564R3: a lambda's call operator is an immediate-escalating function.
consteval int id(int x) { return x; }
auto f = [](int x) constexpr { return id(x); };
static_assert(f(42) == 42);
void g(int n) {
    int y = f(n); // expected-error {{call to immediate function}}
    (void)y;
}
