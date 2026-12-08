// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// expected-no-diagnostics
// [expr.const]/16: a consteval lambda's body in an array bound is an
// immediate function context of its own; the bound's context does not
// reach into it
consteval int id(int n) { return n; }
int g[([](int y) consteval { return id(y); })(3)];
static_assert(sizeof(g) == 3 * sizeof(int));
void f() {
    int a[([](int n) consteval { return id(n); })(3)];
    static_assert(sizeof(a) == 3 * sizeof(int));
}
