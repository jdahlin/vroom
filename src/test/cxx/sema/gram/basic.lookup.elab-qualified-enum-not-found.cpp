// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [basic.lookup.elab]/2: enum N::X finding no enumeration in a complete
// class or a namespace is ill-formed.
template <class T> struct B {
  class Member {};
};
template <> class B<int> {
};
namespace N {}
struct E { enum X { value }; };
void d4(enum B<int>::Member); // expected-error {{no enum named 'Member' in 'B<int>'}}
void d5(enum N::X); // expected-error {{no enum named 'X' in namespace 'N'}}
void d6(enum E::X);
