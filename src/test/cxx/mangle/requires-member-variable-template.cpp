/* [abi:expressions] a trailing requires-clause of a member of a class template naming a static data member template of the class (V8's GraphProcessor::ApplyPendingSplice): Q <source-name> <template-args> */
struct P { void go(); };
template <class NP> class GP {
 public:
  NP np;
  void run(int *b, bool x) { apply(b, 1, x); }
  template <class Q> static constexpr bool Splice = requires(Q *q) { q->go(); };
  void apply(int *b, long n, bool trunc) requires Splice<NP> { np.go(); }
};
void g(GP<P> &p) { p.run(nullptr, true); }
// MANGLE: _ZN2GPI1PE5applyEPilbQ6SpliceIT_E
