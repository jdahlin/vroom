// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [temp.arg.template]/3: a template template-parameter P matches an
// argument template A whose non-type parameters take the values of P's:
// the same type, or an integral type holding every value of P's, with the
// earlier template arguments substituted into P's parameter types.
template<template<int> class T> struct Q {};
template<long long> struct R {};
Q<R> q1;
typedef int N;
template<char *> struct J {};
template<N X, typename N, template<N Y> class T> struct I;
I<123, char *, J> *j;
template<int> struct X5 {};
template<long long> struct X5b {};
template<typename T, template<T> class B = X5> struct X6 {};
X6<int> x6a;
X6<long long, X5b> x6c;
X6<int, X5b> x6d;
X6<short, X5> x6e;
X6<bool, X5> x6f;
X6<unsigned char, X5> x6g;
