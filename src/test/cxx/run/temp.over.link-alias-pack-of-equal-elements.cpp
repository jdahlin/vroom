/* [temp.over.link]/5: an alias template bound to the same pack twice writes one return type */
/* cxx-run-flags: -std=c++20 */
template<class> struct Box {};
template<bool> struct E {};
template<> struct E<true> { using type = int; };
template<template<class> class TT, class X, class... Ts>
using R = typename E<(sizeof(X) > sizeof...(Ts))>::type;
template<class T> R<Box, T, int> f(T);
template<class T> R<Box, T, int> f(T) { return 1; }
int main() { return f(1) != 1; }
