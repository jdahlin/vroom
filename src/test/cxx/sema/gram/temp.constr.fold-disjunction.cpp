// RUN: %clang_cc1 -std=c++2c -fsyntax-only -verify %s
// expected-no-diagnostics
// [temp.constr.fold]: a substitution failure in one element of a disjunction
// fold leaves the others to satisfy it.
template <class T> concept C = true;
struct S { using type = int; };
template <class... T> requires (C<typename T::type> || ...)
constexpr int f() { return 1; }
template <class T, class... U>
requires (C<typename U::type> || ... || C<typename T::type>)
constexpr int g() { return 2; }
static_assert(f<int, S>() == 1);
static_assert(f<S, int>() == 1);
static_assert(g<int, S>() == 2);
static_assert(g<S, int>() == 2);
