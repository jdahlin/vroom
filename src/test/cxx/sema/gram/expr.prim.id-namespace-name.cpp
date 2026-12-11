// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [expr.prim.id.unqual]: a namespace is no expression.
namespace A {}
void f() { A = 0; } // expected-error {{unexpected namespace name}}
