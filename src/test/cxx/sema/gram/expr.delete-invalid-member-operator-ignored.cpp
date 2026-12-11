// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// [basic.stc.dynamic.deallocation]: a member operator delete or new whose
// declaration is in error is invalid in clang, and new and delete
// expressions take the global ones instead.
typedef __SIZE_TYPE__ size_t;
struct S {};
struct T {
  void operator delete(S) {} // expected-error {{1st parameter of 'operator delete' must have type 'void *'}}
  static void *operator new(signed char) throw(); // expected-error {{takes type size_t}}
};
void foo(T *t) { delete t; }
T *bar() { return new T; }
