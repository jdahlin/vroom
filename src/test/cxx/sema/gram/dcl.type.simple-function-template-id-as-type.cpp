// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [dcl.type.simple]/1: a type-name is a class-name or a typedef-name; the
// simple-template-id of a function template is neither.
struct X {
  template <typename T> void f(); // expected-note {{function template 'f' declared here}}
};
template <typename T, typename U> struct Y {
  typedef typename T::template f<U> type; // expected-error {{template name refers to non-type template 'X::template f'}}
};
Y<X, int> yxi; // expected-note {{in instantiation of template class 'Y<X, int>' requested here}}
