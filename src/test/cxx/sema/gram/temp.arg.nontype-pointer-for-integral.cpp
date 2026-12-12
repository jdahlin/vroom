// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.arg.nontype]/2 (C++03 /5): an argument of pointer type has no
// conversion to an integral non-type parameter's type.
template <bool B> struct X {}; // expected-note {{template parameter is declared here}}
int g;
X<&g> x; // expected-error {{must have an integral or enumeration type}}
template <int N> struct Y {}; // expected-note {{template parameter is declared here}}
Y<(int *)0> y; // expected-error {{must have an integral or enumeration type}}
// CWG354: the int* candidate is not viable before C++11 either
template <int *> int both(); // expected-note {{candidate template ignored}}
template <int> int both(); // expected-note {{candidate template ignored}}
int b0 = both<0>();
int b1 = both<(int *)0>(); // expected-error {{no matching function for call to 'both'}}
