// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [dcl.fct]/4, [temp.deduct]/11: only a single unnamed parameter of
// non-dependent type void is the empty parameter list; a parameter whose
// type becomes void by substitution is a parameter of type void, which a
// substitution fails for.
template <typename T> void j(void (*)(T)); // expected-note {{candidate template ignored: substitution failure [with T = void]: argument may not have 'void' type}}
void k() { j<void>(0); } // expected-error {{no matching function for call to 'j'}}
typedef void V;
template <typename T> struct R { void f(V); };
R<int> r;
template <typename T> void z(void) {}
void kz() { z<int>(); }
