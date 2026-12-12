// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [expr.prim.paren]/1: (&Z::m) is &Z::m; before C++11 the parentheses are
// clang's C++11 extension, for a pointer to member as for an address.
struct Z { int int_member; float float_member; };
template <int Z::*pm> struct A7c; // expected-note {{template parameter is declared here}}
A7c<(&Z::int_member)> *a18_4; // expected-warning {{parentheses around address non-type template argument are a C++11 extension}}
A7c<((&Z::float_member))> *a18_5; // expected-warning {{parentheses around address non-type template argument are a C++11 extension}} expected-error {{non-type template argument of type 'float Z::*' cannot be converted to a value of type 'int Z::*'}}
