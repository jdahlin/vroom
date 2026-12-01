// RUN: %clang_cc1 -std=c++14 -fsyntax-only %s
// [expr.unary.noexcept] of a call before C++17: the function's own
// exception specification.
void quiet() noexcept;
void dynamic() throw();
void may();
static_assert(noexcept(quiet()), "");
static_assert(noexcept(dynamic()), "");
static_assert(!noexcept(may()), "");
