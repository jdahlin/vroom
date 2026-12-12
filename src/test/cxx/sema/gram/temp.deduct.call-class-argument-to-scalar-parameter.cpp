// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [temp.deduct.call]/4 (CWG1391): a parameter with no template parameter
// in its type takes part in no deduction; a class argument that does not
// convert to it fails the deduction before the return type is
// substituted.  One that converts through a conversion function does not.
struct A {};
struct B { operator int() const; };
template<typename T> struct C { typename T::error e; };
template<> struct C<B> { typedef int error; };
template<typename T> typename C<T>::error f(int, T);
template<typename T> T f(T, T);
int g(A a) { f(a, a); return 0; }
template<typename T> typename C<T>::error h(int, T);
int k(B b) { return h(b, b); }
