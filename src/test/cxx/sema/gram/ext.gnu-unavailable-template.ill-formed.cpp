// RUN: %clang_cc1 -fsyntax-only -verify %s
// [ext.gnu] a call of a specialization of an unavailable function template
// is an error, except inside an unavailable function.
template <class T> __attribute__((unavailable)) void f(T) {} // expected-note {{explicitly marked unavailable}}
void g() { f(1); } // expected-error {{is unavailable}}
void h() __attribute__((unavailable)) { f(1); }
