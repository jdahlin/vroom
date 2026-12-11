// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.mem.func]/1: a class template only declared has no member to define
// outside it.
template <int M> class D;
template <int M> void D<M>::set() {} // expected-error {{out-of-line definition of 'set' from class 'D<M>' without definition}}
template <typename T> struct E;
template <typename T> int E<T>::n = 0; // expected-error {{out-of-line definition of 'n' from class 'E<T>' without definition}}
