// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [ext:clang_vla] the old offsetof, (size_t)&((S *)0)->m, as an array
// bound: clang folds it to the member's offset.
struct S { char c; int a; int b[4]; };
int x1[(unsigned long)&((S *)0)->a];
// expected-warning@-1 {{variable length array folded to constant array as an extension}}
// expected-warning@-2 {{variable length arrays in C++ are a Clang extension}}
// expected-note@-3 {{cast that performs the conversions of a reinterpret_cast is not allowed in a constant expression}}
int x2[(unsigned long)&reinterpret_cast<const volatile char &>(((S *)0)->b[2])];
// expected-warning@-1 {{variable length array folded to constant array as an extension}}
// expected-warning@-2 {{variable length arrays in C++ are a Clang extension}}
// expected-note@-3 {{cast that performs the conversions of a reinterpret_cast is not allowed in a constant expression}}
int check1[1 - 2 * (sizeof(x1) != 4 * sizeof(int))];
int check2[1 - 2 * (sizeof(x2) != 16 * sizeof(int))];
