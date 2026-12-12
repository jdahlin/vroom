// RUN: %clang_cc1 -std=c++98 -Wno-c++11-extensions -Wno-c++14-extensions -fsyntax-only -verify %s
// expected-no-diagnostics
// [temp.mem]/1, [temp.inst]/7, [dcl.array]/3: a static data member
// template of unknown bound, used before its definition outside the class
// gives the bound; that definition's own template-parameter U is in scope
// for the class's specialization, and the earlier specialization is
// completed by it.
template<typename T> struct A {
  template<typename U> static T x[];
};
int *use_before_definition = A<int>::x<char>;
template<typename T> template<typename U> T A<T>::x[sizeof(U) + 1];
int check[sizeof(A<int>::x<char>) == 2 * sizeof(int) ? 1 : -1];
