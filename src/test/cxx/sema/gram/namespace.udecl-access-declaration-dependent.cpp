// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [ext:clang_access_declarations] C++03's access declaration with a
// qualifier that is a simple-template-id (C<T>::m;).  [temp.res]/5: a
// using-declarator whose dependent qualifier names a type needs typename,
// reported when the template is instantiated; a member access on that
// failed specialization follows from it.
template <class T> struct C {
  int m;
  typedef int type; // expected-note {{target of using declaration}}
};
template <class T> struct D : C<T> {
  C<T>::m; // expected-warning {{access declarations are deprecated; use using declarations instead}}
};
template struct D<int>;
template <class T> struct E : C<T> {
  using C<T>::type; // expected-error {{dependent using declaration resolved to type without 'typename'}}
  void f();
};
void g(E<int> e) { // expected-note {{in instantiation of template class 'E<int>' requested here}}
  e.f();
}
