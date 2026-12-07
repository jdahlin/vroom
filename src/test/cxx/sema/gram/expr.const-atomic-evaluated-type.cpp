// RUN: %clang_cc1 -std=c++14 -fsyntax-only -verify %s
// expected-no-diagnostics
constexpr int f() {
    _Atomic(int) a = 42;
    return a;
}
static_assert(f() == 42, "");
