/* cxx-run-flags: -std=c++20 */
// [temp.deduct.type]/9: tuple<S<E>...> deduces S and the pack E from the
// elements (boost leaf unwrap_tuple).
template<class... T> struct tuple {};
template<class... T> struct unwrap_tuple;
template<> struct unwrap_tuple<tuple<>> { using type = tuple<>; };
template<template<class> class S, class... E>
struct unwrap_tuple<tuple<S<E>...>> { using type = tuple<E...>; };
template<class E> struct slot {};
struct A {}; struct B {};
static_assert(__is_same(unwrap_tuple<tuple<slot<A>, slot<B>>>::type, tuple<A, B>));
static_assert(__is_same(unwrap_tuple<tuple<slot<A>>>::type, tuple<A>));
static_assert(__is_same(unwrap_tuple<tuple<>>::type, tuple<>));
int main() { return 0; }
