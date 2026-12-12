// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// C++03 [expr.const]/1: an integral constant expression reads only const
// variables of integral or enumeration type; a reference to one is not
// one (C++11's [expr.const]/3 made such a reference usable).
const int k = 0;
const int &p = k; // expected-note {{declared here}}
template <int n> struct S {};
S<p> s; // expected-error {{not an integral constant expression}} expected-note {{read of variable}}
S<k> t;
