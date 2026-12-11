// RUN: %clang_cc1 -std=c++98 -Wno-c++11-extensions -fsyntax-only -verify %s
// [impl.clang] before C++11 a returned local is first an rvalue where the
// conversion that chooses is a conversion function with a ref-qualifier.
class C {};
struct A1 {
  operator C() &&;
  operator C() const & = delete;
};
C test1() {
  A1 a;
  return a;
}
struct B1 {
  operator C() const &;
  operator C() && = delete; // expected-note {{explicitly marked deleted here}}
};
C test3() {
  B1 b;
  return b; // expected-error {{conversion function from 'B1' to 'C' invokes a deleted function}}
}
