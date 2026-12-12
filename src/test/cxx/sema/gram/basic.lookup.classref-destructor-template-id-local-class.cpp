// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [basic.lookup.classref]/3: ~X<char> is looked up in the object's class
// and in the context; a local class X that is no template there names
// no type, so the class's lookup decides (CWG305).
template <typename T> struct X {};
void i(X<int> *x) {
  struct X {};
  x->~X<int>();
  x->~X();
}
void j(X<int> *x) {
  struct X {};
  x->~X<char>(); // expected-error {{no member named '~X' in 'X<int>'}}
}
