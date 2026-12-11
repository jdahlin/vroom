// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// a declaration that does not parse holds the names it may declare: not
// the template-arguments of a typename-specifier's template-id before ::
struct A {};
template <class T> struct X { typedef int type; };
typename X<A>::type f( ; // expected-error {{expected expression}}
A *p;
