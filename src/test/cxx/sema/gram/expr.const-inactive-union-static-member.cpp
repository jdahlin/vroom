// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// expected-no-diagnostics
struct A { static constexpr int s() { return 7; } };
union U { int i; A a; };
constexpr U u{1};
static_assert(u.a.s() == 7, "");
