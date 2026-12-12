// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.class.order], [temp.over.link]/5 (CWG1315): partial
// specializations with the same expression of their parameters are
// ordered by the rest; with different ones they are not, and a use both
// match is ambiguous.
template <int I, int J, int K> struct B;
template <int I, int K> struct B<I, I * 2, K> {}; // expected-note {{partial specialization matches}}
B<1, 2, 3> b1;
template <int I> struct B<I, I * 2, 2> { typedef int type; };
B<1, 2, 2>::type b2;
template <int I, int K> struct B<I, I + 1, K> {}; // expected-note {{partial specialization matches}}
B<1, 2, 4> b3; // expected-error {{ambiguous partial specializations of 'B<1, 2, 4>'}}
B<2, 4, 2>::type b4;
