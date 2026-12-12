// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.dep.candidate]/1: a dependent call's argument-dependent lookup at
// the point of instantiation finds functions of an associated namespace
// declared after the template; they are candidates like the others
// (cwg164).
namespace M {
void f(int);
template <class T> int g(T t) { return f(t); }
enum E { e };
int f(E);
int k = g(e);
}

namespace N {
struct S {};
void h(S); // expected-note {{candidate function}}
template <class T> void u(T t) { h(t); } // expected-error {{call to 'h' is ambiguous}}
void h(S, int = 0); // expected-note {{candidate function}}
void v() { u(S()); } // expected-note {{in instantiation of function template specialization 'N::u<N::S>' requested here}}
}
