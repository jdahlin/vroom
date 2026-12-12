// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// T::template TT as a template template argument (CWG398): a dependent
// template-name, known in a specialization, where deduction substitutes
// it and fails when T's TT is no class template.
template <template <class T> class> struct Z {};
template <class T> void h(Z<T::template TT> *) {} // expected-note {{candidate template ignored: substitution failure [with T = D]: 'TT' following the 'template' keyword does not refer to a template}}
struct D { typedef int TT; };
struct E { template <class U> struct TT {}; };
void test() {
  h<D>(0); // expected-error {{no matching function for call to 'h'}}
  h<E>(0);
}
