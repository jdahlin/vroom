// RUN: %clang_cc1 -std=c++98 -fms-extensions -fsyntax-only -verify %s
// [ext:microsoft_declspec] __declspec(thread) gives a variable static
// thread storage duration, as __thread and _Thread_local do: its
// initialization shall be constant ([ext:clang_c11_thread_local]), it
// is one specifier with them, and on a function it is ignored.
int f();
int __declspec(thread) z = f(); // expected-error {{initializer for thread-local variable must be a constant expression}}
int __declspec(thread) w = 1;
__thread int x = f(); // expected-error {{initializer for thread-local variable must be a constant expression}}
__thread int a = 3;
struct S { S(); };
__thread S s; // expected-error {{initializer for thread-local variable must be a constant expression}}
struct T { int i; };
__declspec(thread) T t;
__thread __declspec(thread) int b; // expected-error {{already has a thread-local storage specifier}}
__declspec(thread) int g(); // expected-warning {{only applies to variables}}
int use() { return w + a + t.i; }
