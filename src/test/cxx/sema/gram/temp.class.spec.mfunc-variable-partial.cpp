// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify -Wno-c++11-extensions -Wno-c++14-extensions -Wno-vla-cxx-extension %s
// [temp.class.spec.mfunc]: a partial specialization of a class template's
// member variable template, declared in the class and defined outside it.
template <typename T> struct D1 {
  template <typename U> static U Data;
  template <typename U> static U *Data<U *>;
};
template <typename T> template <typename U> U *D1<T>::Data<U *> = (U *)0;
template int *D1<float>::Data<int *>;

template <typename T> struct A {
  template <typename U> static T y[];
  template <typename U> static T y<U *>[];
};
template <typename T> template <typename U> T A<T>::y<U *>[] = {T(), T(), T()};
typedef char three[sizeof(A<int>::y<char *>) == 3 * sizeof(int) ? 1 : -1];

// [impl.clang] one defined after the class was instantiated is not that
// specialization's, only later ones'
template <typename T> struct S {
  template <typename U> static const int V;
};
template struct S<int>;
template <typename T> template <typename U> const int S<T>::V<U *> = 456;
typedef char later[S<long>::V<int *> == 456 ? 1 : -1];
// expected-error@+1 {{variable length array declaration not allowed at file scope}}
int earlier[S<int>::V<int *>];
