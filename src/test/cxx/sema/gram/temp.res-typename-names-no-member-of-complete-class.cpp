// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.res]/5: in X<B>'s instantiation, typename T::type names a member of
// the complete class B, which has none of that name: ill-formed.
namespace N {
struct A { typedef int type; };
struct B {};
template <typename T> struct X {
  typedef typename T::type type; // expected-error {{no type named 'type' in 'N::B'}}
};
} // namespace N
int i;
N::X<N::A>::type *ip4 = &i;
N::X<N::B>::type *ip5 = &i; // expected-note {{in instantiation of template class 'N::X<N::B>' requested here}}
