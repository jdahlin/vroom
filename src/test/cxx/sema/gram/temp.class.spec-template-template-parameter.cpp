// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.class.spec]/1: a partial specialization specializes a class
// template; a template template-parameter is none.
template <template <class T> class Wibble>
class Wibble<int> {}; // expected-error {{cannot specialize a template template parameter}}
template <class T> struct A {};
template <template <class> class W> struct A<W<int> > {};
