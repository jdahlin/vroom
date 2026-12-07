// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// expected-no-diagnostics
consteval decltype(nullptr) f() { return nullptr; }
constexpr decltype(nullptr) p = f();
static_assert(p == nullptr);
