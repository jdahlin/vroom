// RUN: %clang_cc1 -std=c++17 -fsyntax-only -verify %s
// expected-no-diagnostics
// [temp.class.spec.mfunc]: a specialization of the class only named before
// the partial specialization's definition (a pointer to it) is instantiated
// after it, and has it.
template <class T> struct S {
  template <class U> static const int V;
};
S<int> *p;
template <class T> template <class U> const int S<T>::V<U *> = 456;
static_assert(S<int>::V<int *> == 456, "");
