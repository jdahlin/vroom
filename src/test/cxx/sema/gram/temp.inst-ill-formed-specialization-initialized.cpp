// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.inst]/1: a call whose argument initializes a parameter of a class
// specialization whose implicit instantiation is ill-formed (cwg1391).
template <typename T> struct C { C(int); typename T::error error; }; // expected-error {{type 'int' cannot be used prior to '::' because it has no members}}
template <typename T> void b(C<int> ci, T *p);
void b(...);
void test_b() {
  b(0, 0);
  b<int>(0, 0); // expected-note {{in instantiation of template class 'C<int>' requested here}} expected-note {{while substituting deduced template arguments}}
}
