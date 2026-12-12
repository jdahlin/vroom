// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.pre]/3: a class declaration whose class-head-name is a
// simple-template-id shall be an explicit or a partial specialization.
template <class T> struct A {}; // expected-note {{explicitly specialized declaration is here}}
struct A<double> {}; // expected-error {{template specialization requires 'template<>'}}
namespace N {
struct A<char> {}; // expected-error {{template specialization requires 'template<>'}} expected-error {{class template specialization of 'A' must occur at global scope}}
}
template <> struct A<long> {};
template <class T> struct A<T *> {};
struct E {
  template <class T> struct M;
  template <class T> struct M<T *> {};
};
