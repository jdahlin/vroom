// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [ext:clang_ext_vector_type] ([impl.clang]): an unscoped enumeration is
// an element type, directly or through a template; a pointer, a class or
// a complex type is none.
enum E { e };
struct S {};
typedef E v1 __attribute__((ext_vector_type(4)));
template <typename T> struct V { typedef T type __attribute__((ext_vector_type(4))); };
V<E> a;
typedef int *v2 __attribute__((ext_vector_type(4))); // expected-error {{invalid vector element type 'int *'}}
typedef S v3 __attribute__((ext_vector_type(4))); // expected-error {{invalid vector element type 'S'}}
typedef _Complex float v4 __attribute__((ext_vector_type(4))); // expected-error {{invalid vector element type '_Complex float'}}
