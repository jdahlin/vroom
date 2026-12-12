// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// [temp.class.spec]/8.2: in a member partial specialization of an
// instantiated class template, a parameter whose type is an alias
// template's specialization (X<T>, int) is an argument of an int
// parameter, matched by deduction; one of a non-dependent type as the
// argument of a parameter whose type is the specialization's own type
// parameter is not more specialized than the primary template.
template <typename> using X = int;
template <template <typename> class X> struct C {
  template <typename T, int N, int M> struct D { static const int v = 0; };
  template <typename T, X<T> N> struct D<T *, N, N + 1> {
    static const int v = N + 10;
  };
};
static_assert(C<X>::D<int *, 0, 1>::v == 10, "");
static_assert(C<X>::D<int *, 3, 4>::v == 13, "");
static_assert(C<X>::D<int *, 3, 5>::v == 0, "");
template <typename T> struct E {
  template <typename U, U V> struct F; // expected-note {{template is declared here}}
  template <typename W, T V> struct F<W, V> {}; // expected-error {{not more specialized than the primary template}}
};
E<int>::F<int, 0> e1; // expected-note {{in instantiation of template class 'E<int>' requested here}}
