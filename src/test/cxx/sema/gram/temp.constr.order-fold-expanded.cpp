// RUN: %clang_cc1 -std=c++2c -fsyntax-only -verify %s
// expected-no-diagnostics
// [temp.constr.order]: a fold expanded constraint subsumes another of the
// same operator whose pattern its own subsumes.
template <class T> concept A = (T(), true);
template <class T> concept C = A<T> && true;
template <class... T> requires (A<T> && ...) constexpr int g(T...) { return 0; }
template <class... T> requires (C<T> && ...) constexpr int g(T...) { return 1; }
static_assert(g(0) == 1);
template <class... T> requires (A<T> || ...) constexpr int h(T...) { return 0; }
template <class... T> requires (C<T> || ...) constexpr int h(T...) { return 1; }
static_assert(h(0) == 1);
