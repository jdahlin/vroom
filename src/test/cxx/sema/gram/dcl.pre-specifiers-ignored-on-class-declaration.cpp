// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [dcl.pre]/5: a typedef, storage class or cv-qualifier beside a class or
// enumeration declared alone declares nothing; clang ignores it with a
// warning and the type is declared.
typedef enum { }; // expected-warning {{typedef requires a name}}
typedef struct S { int a; }; // expected-warning {{typedef requires a name}}
static struct T { int b; }; // expected-warning {{'static' is not permitted on a declaration of a type}}
const struct U { int c; }; // expected-warning {{'const' is not permitted on a declaration of a type}}
extern enum E { B }; // expected-warning {{'extern' is not permitted on a declaration of a type}}
S s;
T t;
E e = B;
