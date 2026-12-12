// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [dcl.type.simple]/2: a declaration that begins with a name no lookup
// finds uses it as an unknown type-name: the name is not declared by it,
// and a later declaration of it stands (CWG481's example).
T *x; // expected-error {{unknown type name 'T'}}
template <class T *U> class B { T *x; };
T *y;
U *r; // expected-error {{unknown type name 'U'}}
struct U {};
U u;
