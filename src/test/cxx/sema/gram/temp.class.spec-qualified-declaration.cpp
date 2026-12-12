// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.class.spec]/1: a partial specialization declared by
// class-key nested-name-specifier simple-template-id ; and defined
// later; [temp.class.spec]/6: only where the primary template may be
// defined, so not by a qualified name in another class.
namespace N {
template <class T> struct C;
}
template <class T> struct N::C<T *>;
template <class T> struct N::C<T *> {
  int n;
};
N::C<int *> c;
int k = sizeof(c.n);
struct A {
  template <class T> struct D;
  struct B {
    template <class T> struct A::D<T **>; // expected-error {{non-friend class member 'D' cannot have a qualified name}} \
                                          // expected-error {{class template partial specialization of 'D' not in class 'A' or an enclosing namespace}} \
                                          // expected-note@-2 {{explicitly specialized declaration is here}}
  };
};
