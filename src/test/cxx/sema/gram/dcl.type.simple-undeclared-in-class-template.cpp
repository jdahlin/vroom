// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [dcl.type.simple], [basic.lookup.unqual]: a type-name in a member's
// decl-specifier-seq is looked up where it is, in a class template too:
// a dependent base class is not examined ([temp.dep]/3) and a member
// declared later is not found (a member declaration is no complete-class
// context).
template <typename C> struct S : C {
  static C *f(size_type n, C c); // expected-error {{unknown type name 'size_type'}}
};
struct T {
  static int *g(later n); // expected-error {{unknown type name 'later'}}
  typedef int later;
};
