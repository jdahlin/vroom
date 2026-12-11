// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [ext:gnu_vector_size] before the decl-specifiers: of the declared type.
__attribute__((__vector_size__(sizeof(double)))) double a;
__attribute__((__vector_size__(16))) int v;
int first = v[0];
