// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// expected-no-diagnostics
struct E {};
struct W { E e; };
constexpr int f(W w) {
    W w2 = w;
    (void)w2;
    return 1;
}
extern W w;
static_assert(f(w) == 1, "");
