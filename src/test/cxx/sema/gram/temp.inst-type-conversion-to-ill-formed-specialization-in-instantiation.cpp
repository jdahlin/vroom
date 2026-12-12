// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.inst]/1: T() of a class specialization whose implicit instantiation
// is ill-formed, in a function template's instantiation, is ill-formed too
// (vcc reports it in the instantiating declaration, clang at the class).
template <typename T> struct A { T t; }; // expected-error {{field has incomplete type 'void'}}
struct V { typedef void type; };
template <typename F> void h(F) { A<typename F::type>(); } // expected-note {{in instantiation of template class 'A<void>' requested here}}
void k() { h(V()); } // expected-note {{in instantiation of function template specialization 'h<V>' requested here}}
