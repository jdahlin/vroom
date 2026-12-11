// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [basic.scope.pdecl]/7.2: an elaborated-type-specifier in a member
// declaration of a class template declares the class in the enclosing
// namespace at the template's definition.
template <class T> struct S2 {
  void f(union U2 *);
  struct Own;
  void g(struct Own *);
};
U2 *q;
template <class T> void S2<T>::f(union U2 *) {}
S2<int> s;
void g() { s.f(q); }
