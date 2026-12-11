// RUN: %clang_cc1 -std=c++17 -fsyntax-only -verify %s
// expected-no-diagnostics
// [temp.arg.explicit]/4, [over.over]: a template-id that gives every
// template argument of its only function template names one
// specialization; as an argument it has that function's type, both for
// argument-dependent lookup and for each candidate's conversion.
namespace N {
struct A {};
template <class T> void g(A);
template <class T> int f(void (*)(A), T);
} // namespace N
using N::g;
int x = f(g<int>, 0);

template <class T> void h(T);
void k(void (*)(int));
void k(void (*)(double));
void m() { k(h<int>); }
