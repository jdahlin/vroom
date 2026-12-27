// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// [temp.constr.atomic]/2 with [temp.type]/1: parameter mappings whose
// template-ids have equivalent arguments are identical however the constant
// arguments are written, so E subsumes C.
template <int, class> struct X {};
template <class T> concept A = true;
template <class T> concept B = sizeof(T) != 0;
template <class T> concept C = B<X<1, T>>;
template <class T> concept E = A<T> && B<X<(int)'\1', T>>;
int g(C auto);
int g(E auto);
int k = g(0);
// ... and arguments of another value are not.
template <class T> concept F = A<T> && B<X<2, T>>;
int h(C auto); // expected-note {{candidate}}
int h(F auto); // expected-note {{candidate}}
int m = h(0); // expected-error {{ambiguous}}
