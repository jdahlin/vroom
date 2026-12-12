// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.class.spec]/9: the argument list of a partial specialization
// shall not be identical to the implicit argument list of the primary
// template: the same parameters, of the same kinds and types, in order.
template <typename T, int N, template <typename X> class TT> struct Test0;
template <typename T, int N, template <typename X> class TT>
struct Test0<T, N, TT>; // expected-error {{does not specialize}}
template <class T, class U = int> struct D;
template <class T> struct D<T>;
template <long N> struct L;
template <int N> struct L<N>;
template <class T> struct F;
template <class T> struct F<T *>;
