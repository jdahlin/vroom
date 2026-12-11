// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [temp.explicit]/12: an explicit instantiation definition of a class
// instantiates only the members defined at that point; one defined later
// is instantiated when used (CWG 546).
template<typename T> struct A { void f(); };
template struct A<int>;
template<typename T> void A<T>::f() { T::error; }
