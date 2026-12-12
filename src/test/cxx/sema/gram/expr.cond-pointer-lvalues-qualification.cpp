// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [expr.cond]/4.1: two lvalues of pointer types where one is
// reference-compatible with the other's type (CWG2352) give an lvalue
// of that type; otherwise the result is a prvalue of the composite
// pointer type.
int **p;
const int *const *const q = 0;
__typeof(&(true ? p : q)) x = &(true ? p : q);
const int *const *r;
void *y = &(true ? p : r); // expected-error {{cannot take the address of an rvalue of type 'const int *const *'}}
int ***v;
int *const *const *w;
void *z = &(false ? v : w); // expected-error {{cannot take the address of an rvalue of type 'int *const *const *'}}
