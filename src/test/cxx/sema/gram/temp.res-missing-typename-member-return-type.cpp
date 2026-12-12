// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.res]/5 (C++20, CWG560): a member's out-of-class definition whose
// return type is a dependent qualified name without typename; before
// C++20 clang's extension (-Wc++20-extensions).
template <class T> struct Outer {
  struct Inner {
    Inner *self();
    int get();
  };
  typedef int size_type;
};
template <class T>
Outer<T>::Inner *Outer<T>::Inner::self() { return this; } // expected-warning {{missing 'typename' prior to dependent type name 'Outer<T>::Inner' is a C++20 extension}}
template <class T>
typename Outer<T>::size_type Outer<T>::Inner::get() { return 0; }
Outer<int>::Inner i;
Outer<int>::Inner *p = i.self();
