// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [temp.arg.explicit]/4: f1<E> identifies the specialization of the
// template its arguments complete; the two-parameter template, which they
// leave incomplete, names none, so &f1<E> is int (*)(E) and deduces f0's
// parameters.
template <typename R, typename A1> int f0(R (*)(A1));
template <typename T> int f1(T);
template <typename T, typename U> int f1(T, U);
enum E { e1 };
int i = f0(&f1<E>);
