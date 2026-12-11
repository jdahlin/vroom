// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [dcl.meaning]/1: a qualified conversion-function-id or operator-function-id
// (A::operator int, T::template operator+) names a function declared
// elsewhere, so a declaration that is not analysed declares no operator
// function by it, and the operators used before it stay known (CWG420's
// p->~T() through ptr<int>::operator->).
template <typename T> struct ptr {
  T *operator->() const;
};
template <typename T, typename P> void test(P p) {
  p->~T();
}
template void test<int>(ptr<int>);
void test3(ptr<int> q) {
  typedef int Int;
  q->~Int();
}
struct A { operator int(); };
struct B {
  friend int K::*A::j(); // expected-error {{use of undeclared identifier 'K'}}
  friend A::operator int();
};
