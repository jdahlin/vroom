// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.union.anon]/3: no storage class for an anonymous union in a class
// scope; clang's anonymous struct is only for a class member.
struct E {
  static union { int a; }; // expected-error {{anonymous union at class scope must not have a storage specifier}}
  mutable union { int b; }; // expected-error {{anonymous union at class scope must not have a storage specifier}}
  int c;
};
static struct { int d; }; // expected-error {{anonymous structs and classes must be class members}}
void f() {
  struct { int e; }; // expected-error {{anonymous structs and classes must be class members}}
}
