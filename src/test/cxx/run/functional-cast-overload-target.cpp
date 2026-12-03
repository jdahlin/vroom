/* [expr.type.conv]/2, [over.over]/1: a functional cast to a pointer to
   function type chooses the overload (LLVM's CatchSwitchInst:
   DerefFnTy(handler_helper)) */
struct V { int n; };
struct C {
  static int *h(V *v) { return &v->n; }
  static const int *h(const V *v) { return &v->n; }
  using F = int *(*)(V *);
  using G = const int *(*)(const V *);
  F f() { return F(h); }
  G g() { return G(h); }
  F f2() { return (F)h; }
};
int main() { V v{3}; C c; return *c.f()(&v) + *c.g()(&v) + *c.f2()(&v) == 9 ? 0 : 1; }
