// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [basic.lookup.qual]/1 of C++03: the name before :: is a class or a
// namespace; clang takes an enumeration as written (a C++11 extension), not
// one a template argument substitutes.
namespace N { enum E { a, b }; }
int x = N::E::a; // expected-warning {{use of enumeration in a nested name specifier is a C++11 extension}}
template <typename T> int g() { return T::a; } // expected-error {{type 'N::E' cannot be used prior to '::' because it has no members}}
int y = g<N::E>(); // expected-note {{in instantiation of function template specialization 'g<N::E>' requested here}}
template <typename T> void h() { using T::b; } // expected-error {{type 'N::E' cannot be used prior to '::' because it has no members}}
void z() { h<N::E>(); } // expected-note {{in instantiation of function template specialization 'h<N::E>' requested here}}
