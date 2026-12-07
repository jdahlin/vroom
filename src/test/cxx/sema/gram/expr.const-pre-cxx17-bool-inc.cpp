// RUN: %clang_cc1 -std=c++14 -fsyntax-only -verify %s
// expected-no-diagnostics
constexpr bool f() {
    bool b = false;
    return ++b;
}
static_assert(f(), "");
