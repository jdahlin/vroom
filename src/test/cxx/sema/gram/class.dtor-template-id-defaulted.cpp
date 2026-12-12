// RUN: %clang_cc1 -std=c++17 -fsyntax-only -verify %s
// expected-no-diagnostics
// [class.dtor]/1: ~A<T> as a defaulted destructor's name, and after the
// injected-class-name as the qualifier's last name.
template <class T> struct A { ~A<T>() = default; };
A<int> a;
template <class T> struct B { ~B(); };
template <class T> B<T>::B::~B<T>() {}
B<int> b;
