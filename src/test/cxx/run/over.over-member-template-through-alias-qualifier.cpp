/* [over.over], [basic.lookup.qual]/1: &T::Process with T a template
   parameter bound to a class (or an alias of one) names that class's overload
   set of functions and member templates; static_cast to a member pointer
   type selects from it (V8's turbolev-escape-analysis.cc
   HasSpecificProcess) */
struct N1 {}; struct N2 {};
struct St {};
struct A {
  template <class NodeT> int Process(NodeT *, const St &) { return 1; }
  int Process(N1 *, const St &) { return 2; }
};
template <class T, class NodeT> constexpr bool HasSpecific() {
  using Sig = int (T::*)(NodeT *, const St &);
  return static_cast<Sig>(&T::Process) != &T::template Process<NodeT>;
}
static_assert(HasSpecific<A, N1>());
static_assert(!HasSpecific<A, N2>());
int main() {
  A a; N1 n; N2 m; St s;
  int (A::*p)(N2 *, const St &) = static_cast<int (A::*)(N2 *, const St &)>(&A::Process);
  return (a.*p)(&m, s) + a.Process(&n, s) - 3;
}
