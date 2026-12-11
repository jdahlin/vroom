// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [over.match.best]/2, [temp.func.order]: two specializations whose
// arguments convert by indistinguishable sequences, to different types,
// and that partial ordering does not order: the call is ambiguous (cwg1391
// as clang has it).
template <typename T> int a(T, short); // expected-note {{candidate function}}
template <typename T> int a(T *, char); // expected-note {{candidate function}}
int test_a = a((int *)0, 0); // expected-error {{call to 'a' is ambiguous}}
template <typename T> int b(T, long);
template <typename T> int b(T *, int);
int test_b = b((int *)0, 0);
