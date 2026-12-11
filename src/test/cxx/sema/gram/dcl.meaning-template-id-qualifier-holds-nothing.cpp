// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [dcl.meaning]/1: a declaration not analysed that names X1<T>::... only
// qualifies by the class template: it declares no X1 of this scope, and
// later uses of X1 are analysed.
template <typename T> struct X1 {
  X1(int);
  X1 f2();
};
template <typename T> X1<T>::X1<T>(int) {} // expected-error {{out-of-line constructor for 'X1' cannot have template arguments}}
X1<int> *p;
template <typename T> X1<T> X1<T>::f2() { return *this; }
