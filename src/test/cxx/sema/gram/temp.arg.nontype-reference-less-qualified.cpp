// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.arg.nontype]/2: a less qualified reference parameter is an argument
// for a reference to const, and a use's object does not match it.
template <int, const int &R> struct C; // expected-note {{template}}
template <int &R> struct C<0, R> {};
int n;
C<0, n> c; // expected-error {{undefined}}
