// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// [temp.spec]/5, [temp.explicit]/11-12 (CWG470): an explicit
// instantiation definition of a class template specialization
// instantiates its member classes; another definition of one is a
// duplicate, and a declaration may not follow it.
template <typename T> struct A {
  struct B {};
  struct C {};
};
template struct A<int>; // expected-note {{previous explicit instantiation is here}} expected-note {{explicit instantiation definition is here}}
template struct A<int>::B; // expected-error {{duplicate explicit instantiation of 'B'}}
extern template struct A<int>::C; // expected-error {{explicit instantiation declaration (with 'extern') follows explicit instantiation definition (without 'extern')}}
