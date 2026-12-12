// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [dcl.attr.grammar]/6: an attribute not specified is implementation-
// defined; clang ignores a GNU attribute it does not know, arguments and
// all.
void f() { int x __attribute__((b(({ 0; })))); } // expected-warning {{unknown attribute 'b' ignored}}
int y __attribute__((not_an_attribute)); // expected-warning {{unknown attribute 'not_an_attribute' ignored}}
int z __attribute__((unused));
int w __attribute__((__not_an_attribute__)); // expected-warning {{unknown attribute '__not_an_attribute__' ignored}}
