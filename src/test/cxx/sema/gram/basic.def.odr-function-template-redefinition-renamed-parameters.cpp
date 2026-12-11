// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [basic.def.odr]/1, [temp.over.link]/5 (CWG116): two definitions of
// function templates written alike but for their template parameters'
// names define one template twice.
template <int> struct A {};
template <int N> void f(A<N>) {} // expected-note {{previous definition is here}}
template <int M> void f(A<M>) {} // expected-error {{redefinition of 'f'}}
template <typename T> void f(A<sizeof(T)>) {} // expected-note {{previous definition is here}}
template <typename U> void f(A<sizeof(U)>) {} // expected-error {{redefinition of 'f'}}
template <typename T> void g(T, int) {}
template <typename U> void g(U, long) {}
