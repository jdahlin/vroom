// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.names]/1: a class template's name is a type only with its
// template arguments (no deduction before C++17).
template <typename T> class A; // expected-note {{template is declared here}}
A<A> *a2; // expected-error {{use of class template 'A' requires template arguments}}
A<int> *a3;
namespace ns {
template <typename T> class B {}; // expected-note {{template is declared here}}
}
A<ns::B> a8; // expected-error {{use of class template 'ns::B' requires template arguments}}
A<ns::B<int> > *a9;
