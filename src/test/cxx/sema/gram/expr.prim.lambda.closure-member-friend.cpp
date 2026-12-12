// RUN: %clang_cc1 -std=c++14 -fsyntax-only -verify %s
// [expr.prim.lambda.closure]/2 ([impl.clang]): a closure type's member is
// no friend declaration's target (an error); clang grants the friendship
// all the same, so the call operator reaches X's private member.
auto x = [](int) -> void {};
auto y = [](auto &v) -> void { v.n = 0; };
using T = decltype(x);
using U = decltype(y);
struct X {
  friend void T::operator()(int) const; // expected-error {{a member of a lambda should not be the target of a friend declaration}}
  template <typename A>
  friend void U::operator()(A &) const; // expected-error {{a member of a lambda should not be the target of a friend declaration}}
private:
  int n;
};
void use(X &x) { y(x); }
