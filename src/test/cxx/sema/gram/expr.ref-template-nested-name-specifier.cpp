// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// A class member access whose nested-name-specifier begins with template
// (x.template W<int>::W::n): the first name is looked up in the object's
// class ([basic.lookup.classref]/4), and further components may follow,
// one with template again.  C::C<int> before :: is no constructor name
// ([class.qual]/2 is for lookups that do not ignore function names).
template <typename T> struct W { int n; struct X {}; };
template <typename V> void f() {
  V w;
  (void)w.template W<int>::W::n;
  (void)w.template W<int>::template W<int>::n;
  (void)w.W::template W<int>::n;
}
template void f<W<int> >();
W<int>::W<int>::X x;
W<int>::W<int> y; // expected-error {{qualified reference to 'W' is a constructor name rather than a template name in this context}}
