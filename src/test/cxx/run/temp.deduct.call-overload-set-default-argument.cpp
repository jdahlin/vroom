// [temp.deduct.call]/6, [temp.deduct.type]/5: an overload set argument for
// a parameter of type F (a template parameter) deduces nothing; F's
// default template argument gives it, which picks the member function
// (clang's ExprMutationAnalyzer.cpp tryEachMatch<Expr>(.., &A::f)).
struct E {};
struct D {};
struct A {
  int f(const E *) { return 1; }
  int f(const D *) { return 2; }
  int g();
};
template <typename T, typename F = int (A::*)(const T *)>
int t(A *a, F finder) {
  return (a->*finder)(nullptr);
}
int A::g() { return t<E>(this, &A::f) * 10 + t<D>(this, &A::f); }
int main() {
  A a;
  return a.g() == 12 ? 0 : 1;
}
