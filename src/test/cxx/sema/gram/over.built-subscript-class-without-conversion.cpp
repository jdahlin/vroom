// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [over.built]/14, [expr.sub]/1: a class with neither operator[] nor a
// conversion function takes no subscript.
template <typename T> struct A {};
template <typename T> struct B {};
B<A<void> > b1;
B<A<void> > b2 = b1;
int a = b2[0]; // expected-error {{type 'B<A<void> >' does not provide a subscript operator}}
struct X {};
int arr[2];
int c = arr[X()]; // expected-error {{no viable overloaded operator[] for type 'int[2]'}}
