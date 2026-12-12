// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [over.over]/5: both templates' specializations have the target's type
// and neither template is more specialized: the address is ambiguous.
template <typename T1, typename T2> int f(T1 *, const T2 *); // expected-note {{candidate function}}
template <typename T1, typename T2> int f(const T1 *, T2 *); // expected-note {{candidate function}}
int (*p)(const int *, const int *) = f; // expected-error {{address of overloaded function 'f' is ambiguous}}
template <typename T> int g(T *);
template <typename T> int g(const T *);
int (*q)(const int *) = g;
