// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.inst]/1: a member of a specialization that names what an earlier,
// ill-formed member would have declared follows that error: the
// specialization's instantiation is ill-formed.
template <typename T> struct D {
  typedef typename T::foo foo; // expected-error {{type 'long' cannot be used prior to '::' because it has no members}}
  typedef typename foo::bar bar;
};
D<long> d; // expected-note {{in instantiation of template class 'D<long>' requested here}}
struct H { typedef int foo; };
template <typename T> struct E {
  typedef typename T::foo foo;
  typedef typename T::foo other;
};
E<H> e;
