// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.class.spec]: parameters but no dependent argument.
template <class T> struct B {};
template <class T> struct B<int> {}; // expected-error {{}}
