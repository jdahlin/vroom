// RUN: %clang_cc1 -std=c++98 -pedantic-errors -fsyntax-only -verify %s
// An extension reported as an error still declares what it declares.
template <class... T> struct A {}; // expected-error {{variadic templates are a C++11 extension}}
A<int> a;
template <class T> void f(T) = delete; // expected-error {{deleted function definitions are a C++11 extension}}
void g(A<int>);
